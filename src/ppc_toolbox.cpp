#include "ppc_toolbox.h"
#include "sane_fp.h"
#include "web_engine.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <limits>
#include <sstream>

namespace mac {

namespace {

inline MacPoint unpackPoint(uint32_t word) {
    MacPoint p;
    p.v = static_cast<int16_t>((word >> 16) & 0xFFFFu);
    p.h = static_cast<int16_t>(word & 0xFFFFu);
    return p;
}

inline bool isPopupMenuControl(const PPCControl& c) { return c.procID >= 1008 && c.procID <= 1023; }

inline uint32_t packPoint(MacPoint p) {
    return (static_cast<uint32_t>(static_cast<uint16_t>(p.v)) << 16) |
            static_cast<uint32_t>(static_cast<uint16_t>(p.h));
}

inline MacRGB16 readMacRGB(const Memory& mem, uint32_t addr) {
    MacRGB16 c;
    c.r = mem.read16(addr + 0u);
    c.g = mem.read16(addr + 2u);
    c.b = mem.read16(addr + 4u);
    return c;
}

inline void writeMacRGB(Memory& mem, uint32_t addr, MacRGB16 c) {
    mem.write16(addr + 0u, c.r);
    mem.write16(addr + 2u, c.g);
    mem.write16(addr + 4u, c.b);
}

inline double decodeExt80BE(const uint8_t b[10]) {
    uint16_t signExp = (static_cast<uint16_t>(b[0]) << 8) | b[1];
    bool neg = (signExp & 0x8000u) != 0u;
    int exp = signExp & 0x7FFFu;
    uint64_t mant = 0;
    for (int i = 2; i < 10; ++i) mant = (mant << 8) | b[i];
    if (exp == 0 && mant == 0) return neg ? -0.0 : 0.0;
    if (exp == 0x7FFF) {
        if ((mant & 0x7FFFFFFFFFFFFFFFULL) == 0) {
            return neg ? -std::numeric_limits<double>::infinity()
                       :  std::numeric_limits<double>::infinity();
        }
        return std::numeric_limits<double>::quiet_NaN();
    }
    double val = std::ldexp(static_cast<double>(mant), (exp == 0 ? 1 : exp) - 16383 - 63);
    return neg ? -val : val;
}

inline void encodeExt80BE(double v, uint8_t out[10]) {
    std::memset(out, 0, 10);
    bool neg = std::signbit(v);
    if (std::isnan(v)) {
        out[0] = 0x7Fu; out[1] = 0xFFu; out[2] = 0xC0u;
        return;
    }
    if (std::isinf(v)) {
        out[0] = neg ? 0xFFu : 0x7Fu; out[1] = 0xFFu; out[2] = 0x80u;
        return;
    }
    if (v == 0.0) {
        out[0] = neg ? 0x80u : 0x00u;
        return;
    }
    double av = std::fabs(v);
    int exp2 = 0;
    double norm = std::frexp(av, &exp2); // norm in [0.5, 1.0)
    int biased = exp2 - 1 + 16383;
    uint64_t mant = static_cast<uint64_t>(std::ldexp(norm, 64));
    uint16_t se = static_cast<uint16_t>((neg ? 0x8000u : 0u) | (biased & 0x7FFFu));
    out[0] = static_cast<uint8_t>(se >> 8);
    out[1] = static_cast<uint8_t>(se & 0xFFu);
    for (int i = 0; i < 8; ++i) {
        out[9 - i] = static_cast<uint8_t>(mant & 0xFFu);
        mant >>= 8;
    }
}

} // namespace

// =========================================================================
// Lifecycle & Setup
// =========================================================================
PPCToolbox::PPCToolbox(Memory& mem, PPCCPU& cpu, QuickDraw& qd)
    : mem_(mem), cpu_(cpu), qd_(qd), cqd_(mem, qd) {
    initHandlerTable();
    reset();
}

void PPCToolbox::reset() {
    appRunning_ = false;
    appCrashed_ = false;
    appName_.clear();
    fragment_ = LoadedFragment{};
    ticks_ = 0;
    launchTime_ = std::chrono::steady_clock::now();
    consecutiveNullEvents_ = 0;
    stubs_.clear();
    stubs_.push_back(StubBinding{}); // index 0 unused (stubIds are 1-based)

    windows_.clear();
    menus_.clear();
    menuBar_.clear();
    controls_.clear();
    dialogs_.clear();
    winColorTables_.clear();
    auxWinHandles_.clear();
    deskCPatHandle_ = 0;
    stdFilterTVec_ = 0;
    lists_.clear();
    for (auto& s : paramText_) s.clear();
    events_.clear();
    mousePos_ = {171, 256};
    mouseBtnDown_ = false;
    curModifiers_ = 0x0080;
    keyMap_.fill(0);
    hasCustomCursor_ = false;
    hasColorCursor_ = false;
    cursorHidden_ = false;
    cursorHideLevel_ = 0;
    lastClickTick_ = 0;
    lastClickPos_ = {0, 0};
    lastClickWasDouble_ = false;
    webLastViewport_ = {0, 0, 0, 0};
    webLastWindowPtr_ = 0;
    webLastHasScrollbar_ = true;
    webHasRendered_ = false;
    webNeedsRepaint_ = false;
    webUrlBarHovered_ = false;
    webUrlBarFocused_ = false;
    webViewportHovered_ = false;
    webLastUrl_.clear();
    webLastHtmlHash_ = 0;
    webLastScrollY_ = 0;
    lastWebCursorName_ = "default";
    scrapText_.clear();
    scrapFlavors_.clear();
    scrapHandle_ = 0;
    scrapCount_ = 1;
    scrapInfoPtr_ = 0;

    randSeed_ = 1u;
    strtokState_ = 0;
    stdoutBuf_.clear();
    stdioFiles_.clear();
    mallocSizes_.clear();
    atexitHandlers_.clear();
    tmBufAddr_ = 0;

    openRgnHandle_ = 0;
    openPolyHandle_ = 0;
    polyPoints_.clear();
    growTrack_ = GrowTrackState{};
    dragTrack_ = GrowTrackState{};
    menuTrack_ = MenuTrackState{};
    hilitedMenuID_ = 0;
    ctrlTrack_ = ControlTrackState{};
    boxTrack_ = BoxTrackState{};
    appearanceRegistered_ = false;
    sysResCache_.clear();
    nextSndChannelId_ = 1;
    sndChannels_.clear();
    sndCallbacks_.clear();
    doubleBufStreams_.clear();
    tmTasks_.clear();
    vblTasks_.clear();
    sysOwnerNameHandle_ = 0;
    sysResErrClear_ = false;
    dspStarted_ = false;
    dspContexts_.clear();
    dspContextPtr_ = 0;
    dspBackBufGWorld_ = 0;
    dspState_ = 2;
    otInitialized_ = false;
    otProviders_.clear();
    otConfigs_.clear();
    aeHandlers_.clear();
    iconSuites_.clear();
    pictInfos_.clear();
    aeDescs_.clear();
    oappPosted_ = false;
    teRecs_.clear();
    drags_.clear();
    nextDragRef_ = 1u;
    dragTrackHandlers_.clear();
    dragReceiveHandlers_.clear();
    stdProcTvecs_.fill(0u);
    callLog_.clear();
    callLogSeq_ = 0;
    idleInEventLoop_ = false;
    breakOnEventHit_ = false;
    threads_.clear();
    threads_.push_back(PPCThread{1u, 0u, 0u, 2u, 65536u, 0u, true}); // kApplicationThreadID = 1
    nextThreadId_ = 2u;
    currentThreadId_ = 1u;
    criticalDepth_ = 0;
    moviesEntered_ = false;
    moviesLastErr_ = 0;
    moviesStickyErr_ = 0;
    movies_.clear();
    balloonsEnabled_ = false;
    balloonShowing_ = false;
    lastSpokenText_.clear();
    speechChannels_.clear();
    outputVolume_ = 0x01000100u;
    sysBeepVolume_ = 0x01000100u;
    sysBeepState_ = 1;
    prOpen_ = false;
    prLastErr_ = 0;
    componentInstances_.clear();
    nextComponentInstId_ = 0x00810001u;
    initBuiltinComponents();

    qdGlobalsAddr_ = 0;
    errnoAddr_ = 0;
    stdFilesAddr_ = 0;
    piConstAddr_ = 0;
    nanConstAddr_ = 0;
    infConstAddr_ = 0;
    currentPort_ = 0;
    screenPort_ = 0;
    wMgrPort_ = 0;
    resLoadEnabled_ = true;

    cqd_.reset();
    vfs_.reset();
    cqd_.setResourceLoader([this](uint32_t type, int16_t id, std::vector<uint8_t>& outData) -> bool {
        ResourceFork* rf = vfs_.appResourceFork();
        if (!rf) return false;
        const ResourceEntry* e = rf->find(type, id);
        if (!e) return false;
        outData = e->data;
        return true;
    });

    cpu_.setImportHandler([this](PPCCPU&, uint32_t stubId) {
        this->handleImportCall(stubId);
    });

    stdProcTvecs_.fill(0u);
    cqd_.setBottleneckCallback([this](ColorQD::QDProcSlot /*slot*/, uint32_t procPtr,
                                      const uint32_t* args, int nargs, uint32_t& outRet) -> bool {
        uint32_t tv = resolveUPPToTVector(procPtr);
        if (tv != 0u) {
            outRet = cpu_.callTVector(tv, args, static_cast<uint32_t>(nargs));
            return true;
        }
        if (m68kCallBridge_) {
            uint32_t proc68k = 0u, pInfo = 0u;
            if (resolveUPPToM68k(procPtr, 0u, proc68k, pInfo)) {
                outRet = m68kCallBridge_(proc68k, pInfo, args, nargs);
                return true;
            }
        }
        return false;
    });
}

void PPCToolbox::initDataExports() {
    // 1. Allocate QuickDraw Globals (206 bytes, exact Classic Mac QuickDraw.h layout):
    //    thePort is at +202; offsets below thePort:
    //      -126 (+76):  randSeed (4)
    //      -122 (+80):  screenBits (14: baseAddr -122, rowBytes -118, bounds -116)
    //      -108 (+94):  arrow Cursor (68)
    //      -40  (+162): dkGray, -32 ltGray, -24 gray, -16 black, -8 white
    //       0   (+202): thePort (4)
    qdGlobalsAddr_ = mem_.newPtr(256u, true);
    if (qdGlobalsAddr_) {
        uint32_t tp = qdGlobalsAddr_ + 202u;
        mem_.write32(tp - 126u, 1u);
        mem_.write32(tp - 122u, mem_.activeScreenBase());
        mem_.write16(tp - 118u, static_cast<uint16_t>(mem_.activeScreenRowBytes()));
        mem_.writeRect(tp - 116u, {0, 0,
            static_cast<int16_t>(mem_.screenHeight()), static_cast<int16_t>(mem_.screenWidth())});
        mem_.writeBytes(tp - 40u, QuickDraw::PAT_DKGRAY.data(), 8);
        mem_.writeBytes(tp - 32u, QuickDraw::PAT_LTGRAY.data(), 8);
        mem_.writeBytes(tp - 24u, QuickDraw::PAT_GRAY.data(),   8);
        mem_.writeBytes(tp - 16u, QuickDraw::PAT_BLACK.data(),  8);
        mem_.writeBytes(tp - 8u,  QuickDraw::PAT_WHITE.data(),  8);
    }

    // 2. Initialize main Color QuickDraw GDevice and screen CGrafPort
    //    Keep depth=1 when already in 24-bit RGB24 Hi-Res mode (!indexedColorMode && colorMode)
    //    so 'HRES' PowerPC apps (like MacWeb PPC) preserve crisp 24-bit TrueColor rendering!
    cqd_.initMainDevice(static_cast<int>(mem_.screenWidth()),
                        static_cast<int>(mem_.screenHeight()),
                        mem_.indexedColorMode() ? 8 : 1);

    screenPort_ = mem_.newPtr(108u, true);
    wMgrPort_   = mem_.newPtr(108u, true);
    MacRect scrR = {0, 0, static_cast<int16_t>(mem_.screenHeight()), static_cast<int16_t>(mem_.screenWidth())};
    if (screenPort_) {
        cqd_.initCGrafPort(screenPort_, scrR, scrR, cqd_.mainPixMap());
        currentPort_ = screenPort_;
        if (qdGlobalsAddr_) mem_.write32(qdGlobalsAddr_ + 202u, screenPort_);
    }
    if (wMgrPort_) {
        cqd_.initCGrafPort(wMgrPort_, scrR, scrR, cqd_.mainPixMap());
    }

    // 3. StdCLib & MathLib exported data symbols (errno, _iob/stdin/stdout/stderr, pi, NAN, INFINITY)
    errnoAddr_    = mem_.newPtr(16u, true);
    stdFilesAddr_ = mem_.newPtr(192u, true); // 3 x 64 bytes for stdin/stdout/stderr
    tmBufAddr_    = mem_.newPtr(64u, true);

    piConstAddr_  = mem_.newPtr(24u, true);
    if (piConstAddr_) {
        auto putDbl = [&](uint32_t addr, double d) {
            uint64_t b;
            std::memcpy(&b, &d, 8);
            mem_.write32(addr, static_cast<uint32_t>(b >> 32));
            mem_.write32(addr + 4u, static_cast<uint32_t>(b & 0xFFFFFFFFu));
        };
        putDbl(piConstAddr_, 3.14159265358979323846);
        nanConstAddr_ = piConstAddr_ + 8u;
        putDbl(nanConstAddr_, std::numeric_limits<double>::quiet_NaN());
        infConstAddr_ = piConstAddr_ + 16u;
        putDbl(infConstAddr_, std::numeric_limits<double>::infinity());
    }

    initStdQDProcs();
}

void PPCToolbox::initBuiltinComponents() {
    components_.clear();
    components_.reserve(8u);
    auto add = [&](uint32_t id, const char t[4], const char st[4], const char mf[4],
                   uint32_t ver, const char* name, const char* info) {
        PPCComponentDesc d;
        d.id = id;
        d.type = fourCC(t);
        d.subType = fourCC(st);
        d.manufacturer = fourCC(mf);
        d.flags = 0u;
        d.version = ver;
        d.name = name;
        d.info = info;
        components_.push_back(std::move(d));
    };
    add(0x00800001u, "sdec", "raw ", "appl", 0x00030000u, "Raw Sound Decompressor",      "ClassicMac 8-bit raw PCM audio");
    add(0x00800002u, "sdec", "twos", "appl", 0x00030000u, "PCM Sound Decompressor",      "ClassicMac 16-bit big-endian PCM audio");
    add(0x00800003u, "sdec", "ima4", "appl", 0x00030000u, "IMA4 Sound Decompressor",     "ClassicMac Apple IMA 4:1 ADPCM");
    add(0x00800004u, "scom", "sift", "appl", 0x00030000u, "ClassicMac Sound Mixer",      "ClassicMac multi-channel mixer");
    add(0x00800005u, "imco", "raw ", "appl", 0x00020000u, "QuickDraw Raw Codec",         "ClassicMac Color QuickDraw raw compressor");
    add(0x00800006u, "imdc", "jpeg", "appl", 0x00020000u, "QuickDraw JPEG Decompressor", "ClassicMac stb JPEG decompressor");
    add(0x00800007u, "imdc", "png ", "appl", 0x00020000u, "QuickDraw PNG Decompressor",  "ClassicMac stb PNG decompressor");
    add(0x00800008u, "clok", "tick", "appl", 0x00010000u, "Tick Clock Component",        "ClassicMac 60 Hz TickCount clock");
}

void PPCToolbox::initStdQDProcs() {
    static const char* const kStdNames[14] = {
        "StdText", "StdLine", "StdRect", "StdRRect", "StdOval", "StdArc",
        "StdPoly", "StdRgn", "StdBits", "StdComment", "StdTxMeas",
        "StdGetPic", "StdPutPic", "StdOpcode"
    };
    for (int i = 0; i < 14; ++i) {
        uint32_t tv = 0u;
        registerImportStub("InterfaceLib", kStdNames[i], nullptr, &tv);
        stdProcTvecs_[static_cast<size_t>(i)] = createRoutineDescriptor(tv, 0u);
    }
    cqd_.setStdProcTable(stdProcTvecs_);
}

PEFImportResolver PPCToolbox::makeImportResolver() {
    PEFImportResolver r;
    r.resolve = [this](const std::string& lib, const std::string& sym,
                       uint8_t symClass, bool /*isWeak*/, uint32_t& outStubId) -> uint32_t {
        if (symClass == kPEFDataSymbol) {
            return lookupDataExport(lib, sym);
        }
        HandlerFn fn = lookupHandler(lib, sym);
        StubBinding sb;
        sb.library = lib;
        sb.symbol  = sym;
        sb.fn      = fn;
        sb.missing = (fn == nullptr);
        uint32_t id = static_cast<uint32_t>(stubs_.size());
        stubs_.push_back(std::move(sb));
        outStubId = id;
        return 0u; // Let PEFLoader emit standard stub + TVector
    };
    return r;
}

uint32_t PPCToolbox::registerImportStub(const std::string& library, const std::string& symbol,
                                        uint32_t* outStubAddr, uint32_t* outTvecAddr) {
    HandlerFn fn = lookupHandler(library, symbol);
    StubBinding sb;
    sb.library = library;
    sb.symbol  = symbol;
    sb.fn      = fn;
    sb.missing = (fn == nullptr);
    uint32_t id = static_cast<uint32_t>(stubs_.size());
    stubs_.push_back(std::move(sb));

    uint32_t block = mem_.newPtr(32u, true);
    uint32_t stubAddr = (block + 15u) & ~15u;
    mem_.write32(stubAddr + 0u,  0x44000002u); // sc
    mem_.write32(stubAddr + 4u,  0x4E800020u); // blr
    mem_.write32(stubAddr + 8u,  PPCCPU::STUB_MAGIC);
    mem_.write32(stubAddr + 12u, id);
    uint32_t tvecAddr = stubAddr + 16u;
    mem_.write32(tvecAddr + 0u, stubAddr);
    mem_.write32(tvecAddr + 4u, id);
    if (outStubAddr) *outStubAddr = stubAddr;
    if (outTvecAddr) *outTvecAddr = tvecAddr;
    return id;
}

bool PPCToolbox::launchApplication(const std::string& appName,
                                   const std::vector<uint8_t>& dataFork,
                                   const ResourceFork& rsrc,
                                   std::string& errorMsg,
                                   const MountedVolume* mountedVol) {
    reset();
    mem_.resetAppHeap();
    cpu_.reset();

    appName_ = appName;
    vfs_.initApplication(appName, rsrc, dataFork);
    if (mountedVol) {
        vfs_.mountVolume(*mountedVol);
    }

    // Power Macintosh systems provide Color QuickDraw.
    // Keep Hi-Res 24-bit RGB24 desktop mode for 'HRES'-aware PPC apps (e.g. MacWeb PPC)
    // so TrueType fonts, PNG/JPEG/WebP images, Canvas, and blue text selection render crisply!
    const bool isHiResApp = (rsrc.find(fourCC("HRES"), 0) != nullptr);
    if (!mem_.indexedColorMode() && !isHiResApp) {
        qd_.setColorMode(true);
        qd_.setDisplayMode(640, 480, 8);
    } else if (isHiResApp && !qd_.colorMode()) {
        qd_.setColorMode(true);
    }

    mem_.writePString(lm::CurApName, appName, 31);
    mem_.write8(0x0260u, 7u); // SdVolume = 7 (full Mac speaker volume; 68k MDRV #11 checks $0260!)
    initDataExports();

    auto resolver = makeImportResolver();
    if (!PEFLoader::loadFromForks(dataFork, rsrc, mem_, resolver, fragment_, errorMsg, appName)) {
        return false;
    }

    // Initialize PPC CPU registers for CFM main entry
    cpu_.gpr[1] = fragment_.stackTop;
    cpu_.gpr[2] = fragment_.entryTocAddr;
    cpu_.gpr[12] = fragment_.mainTVectorAddr;
    cpu_.pc = fragment_.entryCodeAddr;
    cpu_.lr = PPCCPU::CALLBACK_RETURN_ADDR;
    cpu_.halted = false;
    cpu_.yieldRequested = false;

    // Run optional CFM fragment initialization routine first
    if (fragment_.initTVectorAddr != 0u) {
        uint32_t initBlock = mem_.newPtr(64u, true);
        uint32_t initArgs[1] = {initBlock};
        cpu_.callTVector(fragment_.initTVectorAddr, initArgs, 1u, 2000000u);
    }

    appRunning_ = true;
    appCrashed_ = false;
    return true;
}

bool PPCToolbox::launchPEF(const std::string& appName,
                           const std::vector<uint8_t>& pefData,
                           const ResourceFork& rsrc,
                           std::string& errorMsg) {
    return launchApplication(appName, pefData, rsrc, errorMsg, nullptr);
}

bool PPCToolbox::launchDemo(const std::string& name, std::string& errorMsg) {
    std::vector<uint8_t> dataFork;
    ResourceFork rsrc;
    std::string appLabel;
    bool built = false;
    if (name == "graphcalc-ppc" || name == "graphcalc" || name == "graphing-calculator") {
        built = buildGraphingCalcPPCApp(dataFork, rsrc);
        appLabel = "Graphing Calculator (PPC)";
    } else if (name == "browser-ppc" || name == "macweb-ppc") {
        built = buildMacWebPPCApp(dataFork, rsrc);
        appLabel = "MacWeb (PPC)";
    } else if (name == "mandelbrot-ppc" || name == "mandelbrot") {
        built = buildMandelbrotPPCApp(dataFork, rsrc);
        appLabel = "Mandelbrot (PPC)";
    } else if (name == "quickdraw-ppc" || name == "qd-ppc") {
        built = buildQuickDrawPPCApp(dataFork, rsrc);
        appLabel = "QuickDraw (PPC)";
    } else if (name == "bounce-ppc") {
        built = buildBouncePPCApp(dataFork, rsrc);
        appLabel = "Bounce (PPC)";
    } else if (name == "raytrace-ppc" || name == "raytracer-ppc" || name == "raytracer") {
        built = buildRaytracerPPCApp(dataFork, rsrc);
        appLabel = "Raytracer (PPC)";
    } else if (name == "synth-ppc" || name == "synth") {
        built = buildSynthPPCApp(dataFork, rsrc);
        appLabel = "Synth & Oscilloscope (PPC)";
    } else if (name == "life-ppc" || name == "life") {
        built = buildLifePPCApp(dataFork, rsrc);
        appLabel = "Conway's Life Lab (PPC)";
    } else if (name == "cube3d-ppc" || name == "3d-ppc" || name == "cube3d") {
        built = buildCube3DPPCApp(dataFork, rsrc);
        appLabel = "3D Solid Renderer (PPC)";
    } else {
        errorMsg = "Unknown PowerPC demo: " + name;
        return false;
    }
    if (!built) {
        errorMsg = "Failed to build PowerPC demo: " + appLabel;
        return false;
    }
    return launchApplication(appLabel, dataFork, rsrc, errorMsg, nullptr);
}

void PPCToolbox::stopApplication() {
    if (appRunning_ && fragment_.termTVectorAddr != 0u && !cpu_.halted) {
        cpu_.callTVector(fragment_.termTVectorAddr, nullptr, 0u, 500000u);
    }
    appRunning_ = false;
    cpu_.halted = true;
    doubleBufStreams_.clear();
    vblTasks_.clear();
    if (audio_) audio_->stopChannel(-1);
}

uint32_t PPCToolbox::invokeAsyncTVector(uint32_t tvecAddr, const uint32_t* args, uint32_t argCount) {
    // Save full volatile + non-volatile PPC CPU context so async VBL/audio interrupts never clobber
    // interrupted computation registers (r0, r3..r12, CR, CTR, XER, FPRs, FPSCR, yieldRequested).
    uint32_t savedGpr[32];
    double   savedFpr[32];
    std::memcpy(savedGpr, cpu_.gpr, sizeof(savedGpr));
    std::memcpy(savedFpr, cpu_.fpr, sizeof(savedFpr));
    uint32_t savedCr     = cpu_.cr;
    uint32_t savedLr     = cpu_.lr;
    uint32_t savedCtr    = cpu_.ctr;
    uint32_t savedXer    = cpu_.xer;
    uint32_t savedFpscr  = cpu_.fpscr;
    uint32_t savedPc     = cpu_.pc;
    bool     savedYield  = cpu_.yieldRequested;
    bool     savedHalted = cpu_.halted;

    // Reserve 256 bytes below current r1 to protect the PowerPC ABI 224-byte red zone
    if (cpu_.gpr[1] > HEAP_BASE + 512u) {
        cpu_.gpr[1] = (cpu_.gpr[1] - 256u) & ~15u;
    }
    uint32_t ret = cpu_.callTVector(tvecAddr, args, argCount, 2000000u);

    std::memcpy(cpu_.gpr, savedGpr, sizeof(savedGpr));
    std::memcpy(cpu_.fpr, savedFpr, sizeof(savedFpr));
    cpu_.cr             = savedCr;
    cpu_.lr             = savedLr;
    cpu_.ctr            = savedCtr;
    cpu_.xer            = savedXer;
    cpu_.fpscr          = savedFpscr;
    cpu_.pc             = savedPc;
    cpu_.yieldRequested = savedYield;
    if (!cpu_.lastError.empty()) {
        // Preserve real crash state if callback faulted
    } else {
        cpu_.halted = savedHalted;
    }
    return ret;
}

void PPCToolbox::tickVBLTasks() {
    if (vblTasks_.empty()) return;
    // Copy list in case a VBL task calls VRemove/VInstall re-entrantly
    std::vector<uint32_t> tasks = vblTasks_;
    for (uint32_t taskPtr : tasks) {
        if (!taskPtr || !appRunning_ || appCrashed_) break;
        uint16_t cnt = mem_.read16(taskPtr + 10u);
        if (cnt == 0u) continue;
        --cnt;
        mem_.write16(taskPtr + 10u, cnt);
        if (cnt == 0u) {
            uint32_t vblAddr = mem_.read32(taskPtr + 6u);
            if (!vblAddr) continue;
            uint32_t tvec = resolveUPPToTVector(vblAddr);
            if (tvec != 0u) {
                uint32_t cbArgs[1] = {taskPtr};
                invokeAsyncTVector(tvec, cbArgs, 1u);
            } else if (m68kCallBridge_) {
                uint32_t proc68k = 0u, effInfo = 0u;
                if (resolveUPPToM68k(vblAddr, 0u, proc68k, effInfo)) {
                    uint32_t cbArgs[1] = {taskPtr};
                    m68kCallBridge_(proc68k, effInfo, cbArgs, 1);
                }
            }
        }
    }
}

bool PPCToolbox::invokePPCRoutineDescriptor(uint32_t rdAddr, const uint32_t* args,
                                            uint32_t argCount, uint32_t& outResult) {
    outResult = 0u;
    uint32_t tvec = resolveUPPToTVector(rdAddr);
    if (!tvec) return false;
    outResult = invokeAsyncTVector(tvec, args, argCount);
    return true;
}

void PPCToolbox::pumpDoubleBufferStream(PPCDoubleBufStream& s) {
    if (!s.active || !audio_) return;
    static constexpr uint32_t kDbBufferReady = 0x00000001u;
    static constexpr uint32_t kDbLastBuffer  = 0x00000004u;
    static constexpr size_t   kTargetCushion = 4096u; // ~93 ms at 44.1 kHz

    for (int iter = 0; iter < 4 && s.active; ++iter) {
        if (audio_->queuedStreamFrames(s.channelId) >= kTargetCushion) break;
        uint32_t dbPtr = s.bufPtr[s.curBuf & 1];
        if (!dbPtr) { s.active = false; break; }

        uint32_t numFrames = mem_.read32(dbPtr + 0u);
        uint32_t flags     = mem_.read32(dbPtr + 4u);
        if ((flags & kDbBufferReady) == 0u) break;

        uint32_t bytesPerFrame = static_cast<uint32_t>(std::max(1, s.numChannels) * (s.sampleSize == 16 ? 2 : 1));
        uint64_t byteCount = static_cast<uint64_t>(numFrames) * bytesPerFrame;
        if (numFrames > 0u && byteCount <= 2u * 1024u * 1024u) {
            std::vector<uint8_t> pcm(static_cast<size_t>(byteCount));
            mem_.readBytes(dbPtr + 16u, pcm.data(), static_cast<uint32_t>(byteCount));
            audio_->enqueueStreamPcm(s.channelId, pcm.data(), numFrames,
                                     s.numChannels, s.sampleSize, s.sampleRate);
        }

        // Mark buffer consumed and advance to alternate double buffer
        mem_.write32(dbPtr + 4u, flags & ~kDbBufferReady);
        s.curBuf ^= 1;

        if ((flags & kDbLastBuffer) != 0u) {
            s.active = false;
            break;
        }

        // Invoke PPC doubleBack callback (chanPtr, dbPtr) to refill the consumed buffer
        if (s.doubleBackUPP != 0u) {
            uint32_t tvec = resolveUPPToTVector(s.doubleBackUPP);
            if (tvec != 0u) {
                uint32_t cbArgs[2] = {s.chanPtr, dbPtr};
                invokeAsyncTVector(tvec, cbArgs, 2u);
            }
        }
        if (numFrames == 0u) break;
    }
}

void PPCToolbox::pumpDoubleBufferStreams() {
    if (!audio_ || doubleBufStreams_.empty()) return;
    std::vector<uint32_t> keys;
    keys.reserve(doubleBufStreams_.size());
    for (const auto& kv : doubleBufStreams_) {
        if (kv.second.active) keys.push_back(kv.first);
    }
    for (uint32_t ch : keys) {
        auto it = doubleBufStreams_.find(ch);
        if (it != doubleBufStreams_.end() && it->second.active) {
            pumpDoubleBufferStream(it->second);
        }
    }
}

void PPCToolbox::tickFrame(uint32_t maxCycles) {
    ++ticks_;
    mem_.write32(lm::Ticks, ticks_);
    mem_.writePoint(lm::Mouse, mousePos_);
    mem_.write8(lm::MBState, mouseBtnDown_ ? 0x00u : 0x80u);
    mem_.writeBytes(lm::KeyMap, keyMap_.data(), 16u);
    if (audio_) audio_->advancePlayback(1.0f / 60.0f);

    if (!appRunning_ || appCrashed_) return;

    // Auto-refresh pump for native PowerPC web apps (MacWeb PPC): whenever async HTML/CSS/
    // images/JS timers/media or scrollbar hold repeat produces updates, mark the front window
    // dirty and trigger an updateEvt so the page repaints live without requiring a click!
    if (web_ && webHasRendered_) {
        bool updated = web_->poll() || webNeedsRepaint_;
        if (web_->isHoldingScrollbar() && web_->tickScrollbarHold(16)) {
            updated = true;
        }
        if (webUrlBarFocused_ && (ticks_ & 15u) == 0u) {
            updated = true;
        }
        if (web_->currentUrl() != webLastUrl_ ||
            std::hash<std::string>{}(web_->pageHtml()) != webLastHtmlHash_ ||
            web_->scrollY() != webLastScrollY_) {
            updated = true;
        }
        if (updated) {
            webNeedsRepaint_ = true;
            if (PPCWindow* fw = frontWindow()) {
                fw->needsUpdate = true;
                bool hasUpd = false;
                for (const auto& ev : events_) {
                    if (ev.what == 6u && ev.message == fw->ptr) { hasUpd = true; break; }
                }
                if (!hasUpd) {
                    PPCEvent ue;
                    ue.what      = 6u; // updateEvt
                    ue.message   = fw->ptr;
                    ue.when      = ticks_;
                    ue.where     = mousePos_;
                    ue.modifiers = curModifiers_;
                    events_.push_back(ue);
                }
            }
        }
    }

    tickVBLTasks();
    pumpDoubleBufferStreams();
    if (m68kFrameTick_) m68kFrameTick_();

    consecutiveNullEvents_ = 0;
    cpu_.yieldRequested = false;
    cpu_.runUntil(PPCCPU::CALLBACK_RETURN_ADDR, maxCycles);
    if (appRunning_ && !appCrashed_ && !cpu_.halted) {
        pumpDoubleBufferStreams();
        if (m68kFrameTick_) m68kFrameTick_();
    }

    if (cpu_.pc == PPCCPU::CALLBACK_RETURN_ADDR) {
        // Main returned cleanly
        appRunning_ = false;
        if (onExitToShell) onExitToShell();
    } else if (cpu_.halted && !cpu_.lastError.empty()) {
        appCrashed_ = true;
    }
}

void PPCToolbox::handleImportCall(uint32_t stubId) {
    if (stubId == 0u || stubId >= stubs_.size()) {
        retU32(0u);
        return;
    }
    StubBinding& sb = stubs_[stubId];
    ++sb.callCount;

    // Record live CFM import call log, deduplicating consecutive/alternating idle polls
    // (WaitNextEvent / GetNextEvent / EventAvail / TickCount / WebPoll) with live (xN) counters!
    const bool isIdleSym = (sb.symbol == "WaitNextEvent" || sb.symbol == "GetNextEvent" ||
                            sb.symbol == "EventAvail"    || sb.symbol == "TickCount" ||
                            sb.symbol == "WebPoll");
    const uint32_t callPc = (cpu_.pc >= 4u) ? (cpu_.pc - 4u) : cpu_.pc;
    const uint32_t callLr = cpu_.lr;
    if (!isIdleSym) idleInEventLoop_ = false;

    bool mergedIdle = false;
    if (isIdleSym && !callLog_.empty()) {
        // Scan trailing contiguous idle entries (up to 4) so WaitNextEvent<->WebPoll cycles
        // tick in place rather than flooding the 128-entry ring buffer and hiding real calls!
        size_t scanned = 0;
        for (auto it = callLog_.rbegin(); it != callLog_.rend() && scanned < 4u; ++it, ++scanned) {
            if (!it->idle) break;
            if (it->symbol == sb.symbol && it->lr == callLr) {
                ++it->count;
                it->seq = ++callLogSeq_;
                mergedIdle = true;
                break;
            }
        }
    }
    if (!mergedIdle) {
        if (callLog_.size() >= kCallLogCap) callLog_.pop_front();
        PPCCallLogEntry ent;
        ent.pc      = callPc;
        ent.lr      = callLr;
        ent.library = sb.library;
        ent.symbol  = sb.symbol;
        ent.count   = 1u;
        ent.seq     = ++callLogSeq_;
        ent.idle    = isIdleSym;
        callLog_.push_back(std::move(ent));
    }

    if (sb.fn) {
        sb.fn(*this);
    } else {
        // Safe non-crashing default for unimplemented imports; recorded in missingImports()
        retU32(0u);
    }
}

// =========================================================================
// Input Injection
// =========================================================================
void PPCToolbox::postMouseDown(int x, int y, uint16_t modifiers) {
    MacPoint pt = {static_cast<int16_t>(y), static_cast<int16_t>(x)};
    int dx = std::abs(static_cast<int>(pt.h) - static_cast<int>(lastClickPos_.h));
    int dy = std::abs(static_cast<int>(pt.v) - static_cast<int>(lastClickPos_.v));
    lastClickWasDouble_ = (lastClickTick_ > 0u && (ticks_ - lastClickTick_) <= 24u && dx <= 5 && dy <= 5);
    lastClickTick_ = ticks_;
    lastClickPos_  = pt;

    mousePos_ = pt;
    mouseBtnDown_ = true;
    curModifiers_ = static_cast<uint16_t>(modifiers & ~0x0080u);
    PPCEvent e;
    e.what = 1; // mouseDown
    e.when = ticks_;
    e.where = mousePos_;
    e.modifiers = curModifiers_;
    events_.push_back(e);
}

void PPCToolbox::postMouseUp(int x, int y, uint16_t modifiers) {
    mousePos_ = {static_cast<int16_t>(y), static_cast<int16_t>(x)};
    mouseBtnDown_ = false;
    curModifiers_ = static_cast<uint16_t>(modifiers | 0x0080u);
    if (web_ && webHasRendered_) {
        if (web_->isDraggingScrollbar() || web_->isHoldingScrollbar()) {
            web_->endScrollbarDrag();
            webNeedsRepaint_ = true;
        }
        if (web_->isSelectingText()) {
            web_->endTextSelection();
            webNeedsRepaint_ = true;
            if (PPCWindow* fw = frontWindow()) fw->needsUpdate = true;
        }
    }
    PPCEvent e;
    e.what = 2; // mouseUp
    e.when = ticks_;
    e.where = mousePos_;
    e.modifiers = curModifiers_;
    events_.push_back(e);
}

void PPCToolbox::postMouseMove(int x, int y, bool buttonDown) {
    mousePos_ = {static_cast<int16_t>(y), static_cast<int16_t>(x)};
    mouseBtnDown_ = buttonDown;

    if (web_ && webHasRendered_ && !dragTrack_.active && !growTrack_.active &&
        !menuTrack_.active && !ctrlTrack_.active && !boxTrack_.active) {
        PPCWindow* fw = webLastWindowPtr_ ? findWindow(webLastWindowPtr_) : frontWindow();
        if (fw && fw->visible && !fw->collapsed) {
            int lx = x - fw->contentRect.left;
            int ly = y - fw->contentRect.top;
            webUrlBarHovered_ = (lx >= 4 && lx < fw->contentRect.width() - 4 && ly >= 22 && ly < 42);
            webViewportHovered_ = webLastViewport_.contains(static_cast<int16_t>(lx), static_cast<int16_t>(ly));
            if (buttonDown) {
                if (web_->isDraggingScrollbar()) {
                    if (web_->handleScrollbarDrag(y)) {
                        webNeedsRepaint_ = true;
                        fw->needsUpdate = true;
                    }
                } else if (web_->isSelectingText()) {
                    int vx = lx - webLastViewport_.left;
                    int vy = ly - webLastViewport_.top;
                    if (web_->updateTextSelection(vx, vy)) {
                        webNeedsRepaint_ = true;
                        fw->needsUpdate = true;
                    }
                }
            } else if (webViewportHovered_) {
                int vx = lx - webLastViewport_.left;
                int vy = ly - webLastViewport_.top;
                updateWebCursorAt(vx, vy);
                if (web_->handleMouseMove(vx, vy, webLastViewport_, webLastHasScrollbar_)) {
                    webNeedsRepaint_ = true;
                    fw->needsUpdate = true;
                }
            } else {
                lastWebCursorName_ = "default";
                hasCustomCursor_ = false;
                hasColorCursor_ = false;
            }
        } else {
            webUrlBarHovered_ = false;
            webViewportHovered_ = false;
            lastWebCursorName_ = "default";
            hasCustomCursor_ = false;
            hasColorCursor_ = false;
        }
    } else {
        webUrlBarHovered_ = false;
        webViewportHovered_ = false;
    }
}

int PPCToolbox::updateWebCursorAt(int vx, int vy) {
    if (!web_ || !webHasRendered_) {
        lastWebCursorName_ = "default";
        hasCustomCursor_ = false;
        hasColorCursor_ = false;
        return 0;
    }
    static const MacCursor kHandCursor = {
        {0x0C00, 0x1200, 0x1200, 0x1200, 0x1360, 0x1298, 0x7296, 0x9249,
         0x8801, 0x4801, 0x4001, 0x2002, 0x2002, 0x1004, 0x1004, 0x0FF8},
        {0x0C00, 0x1E00, 0x1E00, 0x1E00, 0x1FE0, 0x1FF8, 0x7FFE, 0xFFFF,
         0xFFFF, 0x7FFF, 0x7FFF, 0x3FFE, 0x3FFE, 0x1FFC, 0x1FFC, 0x0FF8},
        1, 5
    };
    static const MacCursor kMoveCursor = {
        {0x0100, 0x0380, 0x07C0, 0x0100, 0x0100, 0x2108, 0x610C, 0xFFFE,
         0x610C, 0x2108, 0x0100, 0x0100, 0x07C0, 0x0380, 0x0100, 0x0000},
        {0x0380, 0x07C0, 0x0FE0, 0x0FE0, 0x2388, 0x739C, 0xFFFF, 0xFFFF,
         0xFFFF, 0x739C, 0x2388, 0x0FE0, 0x0FE0, 0x07C0, 0x0380, 0x0000},
        7, 7
    };
    static const MacCursor kNotAllowedCursor = {
        {0x07E0, 0x1818, 0x2004, 0x400A, 0x4012, 0x8021, 0x8041, 0x8081,
         0x8101, 0x8201, 0x4402, 0x4802, 0x2004, 0x1818, 0x07E0, 0x0000},
        {0x07E0, 0x1FF8, 0x3FFC, 0x7FFE, 0x7FFE, 0xFFFF, 0xFFFF, 0xFFFF,
         0xFFFF, 0xFFFF, 0x7FFE, 0x7FFE, 0x3FFC, 0x1FF8, 0x07E0, 0x0000},
        7, 7
    };
    std::string c = web_->cursorAt(vx, vy);
    if (c.empty() || c == "auto") c = "default";
    lastWebCursorName_ = c;
    hasColorCursor_ = false;
    if (c == "pointer" || c == "grab" || c == "grabbing") {
        customCursor_ = kHandCursor; hasCustomCursor_ = true; return 5;
    }
    if (c == "move" || c == "all-scroll") {
        customCursor_ = kMoveCursor; hasCustomCursor_ = true; return 6;
    }
    if (c == "not-allowed" || c == "no-drop") {
        customCursor_ = kNotAllowedCursor; hasCustomCursor_ = true; return 7;
    }
    if (c == "text" || c == "vertical-text") {
        customCursor_ = QuickDraw::standardCursor(CURSOR_IBEAM); hasCustomCursor_ = true; return 1;
    }
    if (c == "wait" || c == "progress") {
        customCursor_ = QuickDraw::standardCursor(CURSOR_WATCH); hasCustomCursor_ = true; return 2;
    }
    if (c == "crosshair") {
        customCursor_ = QuickDraw::standardCursor(CURSOR_CROSS); hasCustomCursor_ = true; return 3;
    }
    if (c == "cell" || c == "copy") {
        customCursor_ = QuickDraw::standardCursor(CURSOR_PLUS); hasCustomCursor_ = true; return 4;
    }
    hasCustomCursor_ = false;
    return 0;
}

void PPCToolbox::postMouseWheel(int deltaY) {
    if (!appRunning_ || !web_ || !webHasRendered_ || deltaY == 0) return;
    web_->scrollBy(deltaY * 36);
    webNeedsRepaint_ = true;
    if (PPCWindow* fw = frontWindow()) fw->needsUpdate = true;
}

bool PPCToolbox::isOverSelectableText() const {
    if (!appRunning_ || !web_ || !webHasRendered_) return false;
    if (dragTrack_.active || growTrack_.active || menuTrack_.active || ctrlTrack_.active || boxTrack_.active) return false;
    return webUrlBarHovered_ || (webViewportHovered_ && web_->isOverSelectableText());
}

void PPCToolbox::setKeyMapBit(uint8_t macVk, bool down) {
    if (macVk >= 128u) return;
    uint8_t mask = static_cast<uint8_t>(1u << (macVk & 7u));
    if (down) keyMap_[macVk >> 3] |= mask;
    else      keyMap_[macVk >> 3] &= static_cast<uint8_t>(~mask);
    mem_.writeBytes(lm::KeyMap, keyMap_.data(), 16u);
}

void PPCToolbox::postKeyDown(uint8_t ascii, uint8_t macKeyCode, uint16_t modifiers) {
    // Avoid corrupting KeyMap[0] ('A' key) when host SDL_TEXTINPUT passes macKeyCode == 0 for non-'A' chars
    if (macKeyCode < 128u && (macKeyCode != 0u || ascii == 'a' || ascii == 'A' || ascii == 0x01u)) {
        setKeyMapBit(macKeyCode, true);
    }
    PPCEvent e;
    e.what = 3; // keyDown
    e.message = (static_cast<uint32_t>(macKeyCode) << 8) | ascii;
    e.when = ticks_;
    e.where = mousePos_;
    e.modifiers = modifiers;
    events_.push_back(e);
}

void PPCToolbox::postKeyUp(uint8_t ascii, uint8_t macKeyCode, uint16_t modifiers) {
    if (macKeyCode < 128u && (macKeyCode != 0u || ascii == 'a' || ascii == 'A' || ascii == 0x01u)) {
        setKeyMapBit(macKeyCode, false);
    }
    PPCEvent e;
    e.what = 4; // keyUp
    e.message = (static_cast<uint32_t>(macKeyCode) << 8) | ascii;
    e.when = ticks_;
    e.where = mousePos_;
    e.modifiers = modifiers;
    events_.push_back(e);
}

// =========================================================================
// Diagnostics & String / Mixed-Mode Helpers
// =========================================================================
std::vector<PPCMissingImport> PPCToolbox::missingImports() const {
    std::vector<PPCMissingImport> out;
    for (size_t i = 1; i < stubs_.size(); ++i) {
        if (stubs_[i].missing && stubs_[i].callCount > 0u) {
            out.push_back({stubs_[i].library, stubs_[i].symbol, stubs_[i].callCount});
        }
    }
    return out;
}

std::vector<PPCImportInfo> PPCToolbox::loadedImports() const {
    std::vector<PPCImportInfo> out;
    out.reserve(stubs_.size());
    for (size_t i = 1; i < stubs_.size(); ++i) {
        out.push_back({stubs_[i].library, stubs_[i].symbol, stubs_[i].callCount, stubs_[i].missing});
    }
    return out;
}

std::string PPCToolbox::formatDiagnostics() const {
    std::ostringstream oss;
    oss << "PPC App: " << appName_ << " (PC=0x" << std::hex << cpu_.pc
        << ", LR=0x" << cpu_.lr << ", R1=0x" << cpu_.gpr[1]
        << ", R2=0x" << cpu_.gpr[2] << ", insns=" << std::dec << cpu_.totalInstructions << ")\n";
    if (!cpu_.lastError.empty()) oss << "LastError: " << cpu_.lastError << "\n";
    auto missing = missingImports();
    if (!missing.empty()) {
        oss << "Missing Imports Called (" << missing.size() << "):\n";
        for (const auto& m : missing) {
            oss << "  " << m.library << "::" << m.symbol << " (" << m.callCount << "x)\n";
        }
    }
    return oss.str();
}

std::string PPCToolbox::readCString(uint32_t addr, size_t maxLen) const {
    if (!addr) return {};
    std::string out;
    for (size_t i = 0; i < maxLen; ++i) {
        uint8_t c = mem_.read8(addr + static_cast<uint32_t>(i));
        if (c == 0) break;
        out.push_back(static_cast<char>(c));
    }
    return out;
}

void PPCToolbox::writeCString(uint32_t addr, const std::string& s, size_t maxBufSize) {
    if (!addr) return;
    size_t n = s.size();
    if (maxBufSize > 0u) {
        if (n >= maxBufSize) n = maxBufSize - 1u;
    }
    if (n > 0u) mem_.writeBytes(addr, s.data(), static_cast<uint32_t>(n));
    mem_.write8(addr + static_cast<uint32_t>(n), 0u);
}

uint32_t PPCToolbox::createRoutineDescriptor(uint32_t tvecAddr, uint32_t procInfo, uint8_t isa) {
    if (!tvecAddr) return 0u;
    uint32_t rd = mem_.newPtr(32u, true);
    if (!rd) return 0u;
    mem_.write16(rd + 0u,  0xAAFEu); // goMixedModeTrap
    mem_.write8 (rd + 2u,  7u);      // kRoutineDescriptorVersion
    mem_.write8 (rd + 3u,  0u);      // flags
    mem_.write16(rd + 10u, 0u);      // routineCount (0 = 1 record)
    mem_.write32(rd + 12u, procInfo);
    mem_.write8 (rd + 17u, isa);     // 1 = kPowerPCISA, 0 = kM68kISA
    mem_.write32(rd + 20u, tvecAddr);
    return rd;
}

uint32_t PPCToolbox::createFatRoutineDescriptor(uint32_t m68kProc, uint32_t ppcProc, uint32_t procInfo) {
    if (!m68kProc && !ppcProc) return 0u;
    if (!m68kProc) return createRoutineDescriptor(ppcProc, procInfo, 1u);
    if (!ppcProc)  return createRoutineDescriptor(m68kProc, procInfo, 0u);
    uint32_t rd = mem_.newPtr(52u, true);
    if (!rd) return 0u;
    mem_.write16(rd + 0u,  0xAAFEu);
    mem_.write8 (rd + 2u,  7u);
    mem_.write16(rd + 10u, 1u); // routineCount = 1 (2 records)
    // Record 0: PowerPC
    mem_.write32(rd + 12u, procInfo);
    mem_.write8 (rd + 17u, 1u);
    mem_.write32(rd + 20u, ppcProc);
    // Record 1: 68k
    mem_.write32(rd + 32u, procInfo);
    mem_.write8 (rd + 37u, 0u);
    mem_.write32(rd + 40u, m68kProc);
    return rd;
}

uint32_t PPCToolbox::resolveUPPToTVector(uint32_t upp) const {
    if (!upp) return 0u;
    // In Classic Mac OS Mixed Mode, PowerPC UPPs are ALWAYS RoutineDescriptors (0xAAFE)
    // with a RoutineRecord whose ISA == kPowerPCISA (1).
    if (mem_.read16(upp) == 0xAAFEu) {
        uint16_t count = std::min<uint16_t>(static_cast<uint16_t>(mem_.read16(upp + 10u) + 1u), 8u);
        for (uint16_t i = 0; i < count; ++i) {
            uint32_t rr = upp + 12u + static_cast<uint32_t>(i) * 20u;
            if (mem_.read8(rr + 5u) == 1u) {
                uint32_t desc = mem_.read32(rr + 8u);
                if (desc != 0u) return desc;
            }
        }
        return 0u;
    }
    return 0u;
}

bool PPCToolbox::resolveUPPToM68k(uint32_t upp, uint32_t fallbackProcInfo,
                                  uint32_t& outProc68k, uint32_t& outProcInfo) const {
    outProc68k = 0u;
    outProcInfo = fallbackProcInfo;
    if (!upp) return false;
    if (mem_.read16(upp) == 0xAAFEu) {
        uint16_t count = std::min<uint16_t>(static_cast<uint16_t>(mem_.read16(upp + 10u) + 1u), 8u);
        for (uint16_t i = 0; i < count; ++i) {
            uint32_t rr = upp + 12u + static_cast<uint32_t>(i) * 20u;
            if (mem_.read8(rr + 5u) == 0u) { // kM68kISA
                uint32_t desc = mem_.read32(rr + 8u);
                if (desc != 0u) {
                    outProc68k = desc;
                    uint32_t rrInfo = mem_.read32(rr + 0u);
                    outProcInfo = rrInfo ? rrInfo : fallbackProcInfo;
                    return true;
                }
            }
        }
        return false;
    }
    // Raw 68k ProcPtr inside emulated RAM
    if (upp >= HEAP_BASE && upp < RAM_SIZE) {
        outProc68k = upp;
        outProcInfo = fallbackProcInfo;
        return true;
    }
    return false;
}

// =========================================================================
// Region / Window / Control / Dialog / Event Internal Helpers
// =========================================================================
uint32_t PPCToolbox::createRectRegion(const MacRect& r) {
    uint32_t h = mem_.newHandle(10u, true);
    if (h) setRegionRect(h, r);
    return h;
}

MacRect PPCToolbox::regionToRect(uint32_t rgnHandle) const {
    if (!rgnHandle) return {0, 0, 0, 0};
    uint32_t p = mem_.derefHandle(rgnHandle);
    if (!p) return {0, 0, 0, 0};
    return mem_.readRect(p + 2u);
}

void PPCToolbox::setRegionRect(uint32_t rgnHandle, const MacRect& r) {
    if (!rgnHandle) return;
    if (mem_.getHandleSize(rgnHandle) < 10u) mem_.setHandleSize(rgnHandle, 10u);
    uint32_t p = mem_.derefHandle(rgnHandle);
    if (!p) return;
    mem_.write16(p + 0u, 10u);
    mem_.writeRect(p + 2u, r);
}

PPCWindow* PPCToolbox::findWindow(uint32_t ptr) {
    for (auto& w : windows_) {
        if (w.ptr == ptr) return &w;
    }
    return nullptr;
}

PPCWindow* PPCToolbox::frontWindow() {
    for (auto it = windows_.rbegin(); it != windows_.rend(); ++it) {
        if (it->visible) return &(*it);
    }
    return nullptr;
}

PPCDialog* PPCToolbox::findDialog(uint32_t ptr) {
    for (auto& d : dialogs_) {
        if (d.ptr == ptr) return &d;
    }
    return nullptr;
}

std::vector<PPCToolbox::MenuBarSlot> PPCToolbox::computeMenuBarSlots() const {
    std::vector<MenuBarSlot> slots;
    uint16_t mbarH = mem_.read16(lm::MBarHeight);
    if (mbarH == 0u) return slots;
    int x = 14;
    for (uint32_t mh : menuBar_) {
        for (const auto& m : menus_) {
            if (m.handle == mh) {
                std::string label = (m.title == "\x14" || m.title == "@") ? "*" : m.title;
                int tw = BitmapFonts::stringWidth(FONT_CHICAGO, label, 0);
                MacRect r = {0, static_cast<int16_t>(x - 6),
                             static_cast<int16_t>(mbarH - 1), static_cast<int16_t>(x + tw + 8)};
                slots.push_back({mh, m.menuID, r, label});
                x += tw + 14;
                break;
            }
        }
    }
    return slots;
}

PPCMenu* PPCToolbox::findMenuByHandle(uint32_t h) {
    for (auto& m : menus_) if (m.handle == h) return &m;
    return nullptr;
}

PPCMenu* PPCToolbox::findMenuByID(int16_t id) {
    for (auto& m : menus_) if (m.menuID == id) return &m;
    return nullptr;
}

PPCControl* PPCToolbox::findControlByHandle(uint32_t h) {
    for (auto& c : controls_) if (c.handle == h) return &c;
    return nullptr;
}

void PPCToolbox::syncControlRecordToRam(const PPCControl& c) {
    if (!c.handle) return;
    uint32_t p = mem_.derefHandle(c.handle);
    if (!p) return;
    mem_.write32(p + 4u, c.windowPtr);
    mem_.writeRect(p + 8u, c.rect);
    mem_.write8 (p + 16u, c.visible ? 0xFFu : 0x00u);
    mem_.write8 (p + 17u, c.active ? c.hilite : 255u);
    mem_.write16(p + 20u, static_cast<uint16_t>(c.value));
    mem_.write16(p + 22u, static_cast<uint16_t>(c.minVal));
    mem_.write16(p + 24u, static_cast<uint16_t>(c.maxVal));
    mem_.write32(p + 28u, c.actionProc);
    mem_.write32(p + 32u, c.refCon);
}

void PPCToolbox::drawAppMenuBar() {
    uint16_t mbarH = mem_.read16(lm::MBarHeight);
    if (mbarH == 0u) return;
    GrafState saved = qd_.state();
    PortSurface savedSurf = qd_.targetSurface();
    qd_.clearTargetSurface();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    qd_.setForeColor({0, 0, 0});
    qd_.setBackColor({255, 255, 255});
    MacRect bar = {0, 0, static_cast<int16_t>(mbarH), static_cast<int16_t>(mem_.screenWidth())};
    qd_.fillRect(bar, QuickDraw::PAT_WHITE);
    qd_.moveTo(0, static_cast<int16_t>(mbarH - 1));
    qd_.lineTo(static_cast<int16_t>(mem_.screenWidth() - 1), static_cast<int16_t>(mbarH - 1));
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txSize = 12;
    qd_.state().txMode = srcOr;
    auto slots = computeMenuBarSlots();
    for (const auto& sl : slots) {
        if (hilitedMenuID_ != 0 && sl.menuID == hilitedMenuID_) {
            qd_.fillRect(sl.rect, QuickDraw::PAT_BLACK);
            qd_.setForeColor({255, 255, 255});
            qd_.drawStringAt(static_cast<int16_t>(sl.rect.left + 6), 14, sl.label);
            qd_.setForeColor({0, 0, 0});
        } else {
            qd_.drawStringAt(static_cast<int16_t>(sl.rect.left + 6), 14, sl.label);
        }
    }
    qd_.setTargetSurface(savedSurf);
    qd_.state() = saved;
    if (currentPort_) cqd_.syncQuickDrawFromPort(currentPort_);
}

bool PPCToolbox::windowHasGrowBox(int16_t procID) {
    // Classic Mac WDEF IDs with a bottom-right grow box:
    //   0 = documentProc, 8 = zoomDocProc
    // Non-growable: 1=dBoxProc, 2=plainDBox, 3=altDBoxProc, 4=noGrowDocProc,
    //               5=movableDBoxProc, 12=zoomNoGrow, 16=rDocProc
    return procID == 0 || procID == 8;
}

bool PPCToolbox::windowHasZoomBox(int16_t procID) {
    return procID == 8 || procID == 12;
}

MacRect PPCToolbox::windowZoomRect(const PPCWindow& w) {
    return {
        static_cast<int16_t>(w.contentRect.top - 16),
        static_cast<int16_t>(w.contentRect.right - 20),
        static_cast<int16_t>(w.contentRect.top - 3),
        static_cast<int16_t>(w.contentRect.right - 7)
    };
}

bool PPCToolbox::isScrollbarControl(const PPCControl& c) {
    return c.procID == 16 || c.procID == 384 || c.procID == 385 || c.procID == 386;
}

void PPCToolbox::drawWindowChrome(const PPCWindow& w, bool active, bool eraseContent) {
    qd_.clearTargetSurface();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    bool hasClose = w.hasGoAway && (w.procID == 0 || w.procID == 8);
    bool hasGrow  = windowHasGrowBox(w.procID);
    bool hasZoom  = windowHasZoomBox(w.procID);
    qd_.drawWindowFrame(w.contentRect, w.title, active, hasClose, hasGrow, hasZoom, w.collapsed, w.procID, eraseContent);
    if (currentPort_) cqd_.syncQuickDrawFromPort(currentPort_);
}

void PPCToolbox::drawGrowOutlineXOR(const MacRect& contentRect, int16_t procID, bool showGrowGuides) {
    GrafState savedState = qd_.state();
    PortSurface savedSurf = qd_.targetSurface();

    qd_.clearTargetSurface();
    uint16_t mbarH = mem_.read16(lm::MBarHeight);
    qd_.setClipRect({static_cast<int16_t>(mbarH), 0,
                     static_cast<int16_t>(mem_.screenHeight()),
                     static_cast<int16_t>(mem_.screenWidth())});
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    qd_.state().penPat  = QuickDraw::PAT_GRAY;
    qd_.state().penMode = patXor;

    int bp = procID & 0x0F;
    bool hasTitle = (procID >= 16) || !(bp == 1 || bp == 2 || bp == 3);
    int16_t titleH = hasTitle ? 19 : 0;

    MacRect outer = {
        static_cast<int16_t>(contentRect.top - titleH),
        contentRect.left,
        contentRect.bottom,
        contentRect.right
    };
    qd_.frameRect(outer);

    // Title bar separator line inside outer frame (disjoint from outer border pixels)
    if (hasTitle && contentRect.width() > 2 &&
        contentRect.top > outer.top && contentRect.top < outer.bottom - 1) {
        qd_.fillSpanLocal(contentRect.top, outer.left + 1, outer.right - 1, QuickDraw::PAT_GRAY, patXor);
    }

    // Classic Mac scrollbar/grow-box interior guide lines (GrowWindow only; DragWindow uses crisp outer+titlebar frame)
    if (showGrowGuides && contentRect.width() > 32 && contentRect.height() > 32) {
        int gx = contentRect.right - 16;
        int gy = contentRect.bottom - 16;
        for (int y = contentRect.top + 1; y < contentRect.bottom - 1; ++y) {
            qd_.fillSpanLocal(y, gx, gx + 1, QuickDraw::PAT_GRAY, patXor);
        }
        qd_.fillSpanLocal(gy, contentRect.left + 1, gx, QuickDraw::PAT_GRAY, patXor);
    }

    qd_.setTargetSurface(savedSurf);
    qd_.state() = savedState;
    if (currentPort_) cqd_.syncQuickDrawFromPort(currentPort_);
    // Always mark display/VRAM dirty so the live dotted gray XOR outline renders every drag frame!
    mem_.markDisplayDirty();
    if (mem_.indexedColorMode()) mem_.markVramDirty();
}

void PPCToolbox::drawGrowIconInternal(uint32_t winPtr) {
    PPCWindow* w = findWindow(winPtr);
    if (!w || !w->visible || !windowHasGrowBox(w->procID)) return;

    MacRect pr = mem_.readRect(w->ptr + 16u);
    if (pr.width() < 16 || pr.height() < 16) return;

    uint32_t savedPort = currentPort_;
    GrafState savedState = qd_.state();
    PortSurface savedSurf = qd_.targetSurface();

    cqd_.syncQuickDrawFromPort(w->ptr);
    qd_.penNormal();
    qd_.setForeColor({0, 0, 0});
    qd_.setBackColor({255, 255, 255});

    bool active = w->hilited && (frontWindow() == w);
    bool usePlatinum = qd_.colorMode() && !mem_.indexedColorMode();

    int16_t gx = static_cast<int16_t>(pr.right - 16);
    int16_t gy = static_cast<int16_t>(pr.bottom - 16);

    // Classic Mac vertical & horizontal scrollbar separator lines
    qd_.moveTo(gx, pr.top);
    qd_.lineTo(gx, static_cast<int16_t>(pr.bottom - 1));
    qd_.moveTo(pr.left, gy);
    qd_.lineTo(static_cast<int16_t>(pr.right - 1), gy);

    // 16x16 bottom-right grow box
    MacRect gbox = {gy, gx, pr.bottom, pr.right};
    if (usePlatinum) qd_.fillRectRGB(gbox, {228, 228, 238});
    else             qd_.fillRect(gbox, QuickDraw::PAT_WHITE);
    qd_.frameRect(gbox);

    // Authentic overlapping double-square Classic Mac grow icon when active
    if (active) {
        if (usePlatinum) qd_.setForeColor({60, 64, 104});
        qd_.frameRect({static_cast<int16_t>(gy + 3), static_cast<int16_t>(gx + 3),
                       static_cast<int16_t>(gy + 10), static_cast<int16_t>(gx + 10)});
        MacRect frontSq = {static_cast<int16_t>(gy + 5), static_cast<int16_t>(gx + 5),
                           static_cast<int16_t>(gy + 13), static_cast<int16_t>(gx + 13)};
        if (usePlatinum) qd_.fillRectRGB(frontSq, {204, 206, 226});
        else             qd_.fillRect(frontSq, QuickDraw::PAT_WHITE);
        qd_.frameRect(frontSq);
    }

    qd_.setTargetSurface(savedSurf);
    qd_.state() = savedState;
    currentPort_ = savedPort;
    if (savedPort) cqd_.syncQuickDrawFromPort(savedPort);
}

void PPCToolbox::sizeWindowInternal(uint32_t winPtr, int16_t nw, int16_t nh, bool fUpdate) {
    PPCWindow* w = findWindow(winPtr);
    if (!w || nw <= 0 || nh <= 0) return;

    MacRect oldContent = w->contentRect;
    int bp = w->procID & 0x0F;
    int16_t titleH = (w->procID < 16 && (bp == 1 || bp == 2 || bp == 3)) ? 0 : 19;

    w->contentRect.right  = static_cast<int16_t>(w->contentRect.left + nw);
    w->contentRect.bottom = static_cast<int16_t>(w->contentRect.top  + nh);
    if (auto* d = findDialog(winPtr)) {
        d->bounds = w->contentRect;
    }

    // Update CGrafPort / GrafPort portRect (preserving SetOrigin offset), PixMap bounds, and visRgn (+24)
    MacRect oldPortRect = mem_.readRect(w->ptr + 16u);
    MacRect newPortRect = {
        oldPortRect.top,
        oldPortRect.left,
        static_cast<int16_t>(oldPortRect.top  + nh),
        static_cast<int16_t>(oldPortRect.left + nw)
    };
    mem_.writeRect(w->ptr + 16u, newPortRect);

    MacRect localBounds = {
        static_cast<int16_t>(newPortRect.top  - w->contentRect.top),
        static_cast<int16_t>(newPortRect.left - w->contentRect.left),
        static_cast<int16_t>(newPortRect.top  - w->contentRect.top  + static_cast<int>(mem_.screenHeight())),
        static_cast<int16_t>(newPortRect.left - w->contentRect.left + static_cast<int>(mem_.screenWidth()))
    };
    cqd_.setPortBounds(w->ptr, localBounds);

    if (uint32_t visRgn = mem_.read32(w->ptr + 24u)) {
        setRegionRect(visRgn, newPortRect);
    }

    // Update WindowRecord strucRgn (+114), contRgn (+118), and updateRgn (+122)
    MacRect strucRect = {
        static_cast<int16_t>(w->contentRect.top - titleH),
        static_cast<int16_t>(w->contentRect.left - 1),
        static_cast<int16_t>(w->contentRect.bottom + 1),
        static_cast<int16_t>(w->contentRect.right + 1)
    };
    if (uint32_t sr = mem_.read32(w->ptr + 114u)) setRegionRect(sr, strucRect);
    if (uint32_t cr = mem_.read32(w->ptr + 118u)) setRegionRect(cr, w->contentRect);

    if (fUpdate) {
        if (uint32_t ur = mem_.read32(w->ptr + 122u)) setRegionRect(ur, w->contentRect);
        w->needsUpdate = true;
    }

    if (w->visible) {
        bool shrank = (w->contentRect.right < oldContent.right) || (w->contentRect.bottom < oldContent.bottom);
        bool grewW  = (w->contentRect.right > oldContent.right);
        bool grewH  = (w->contentRect.bottom > oldContent.bottom);

        qd_.clearTargetSurface();
        uint16_t mbarH = mem_.read16(lm::MBarHeight);
        qd_.setClipRect({static_cast<int16_t>(mbarH), 0,
                         static_cast<int16_t>(mem_.screenHeight()),
                         static_cast<int16_t>(mem_.screenWidth())});
        qd_.setOrigin(0, 0);
        qd_.setForeColor({0, 0, 0});
        qd_.setBackColor({255, 255, 255});

        if (shrank) {
            MacRect oldOuter = {
                std::max<int16_t>(static_cast<int16_t>(mbarH), static_cast<int16_t>(oldContent.top - titleH - 1)),
                static_cast<int16_t>(oldContent.left - 2),
                static_cast<int16_t>(oldContent.bottom + 3),
                static_cast<int16_t>(oldContent.right + 3)
            };
            qd_.fillRect(oldOuter, QuickDraw::PAT_GRAY);
            PPCWindow* fw = frontWindow();
            for (const auto& ow : windows_) {
                if (!ow.visible || ow.ptr == w->ptr) continue;
                drawWindowChrome(ow, &ow == fw, false);
            }
        }
        if (grewW) {
            MacRect rightStrip = {
                w->contentRect.top,
                std::max(w->contentRect.left, static_cast<int16_t>(oldContent.right - 16)),
                w->contentRect.bottom,
                w->contentRect.right
            };
            qd_.fillRect(rightStrip, QuickDraw::PAT_WHITE);
        }
        if (grewH) {
            MacRect bottomStrip = {
                std::max(w->contentRect.top, static_cast<int16_t>(oldContent.bottom - 16)),
                w->contentRect.left,
                w->contentRect.bottom,
                w->contentRect.right
            };
            qd_.fillRect(bottomStrip, QuickDraw::PAT_WHITE);
        }

        drawWindowChrome(*w, frontWindow() == w, false);
        w->frameDrawn = true;
    }

    if (currentPort_) {
        cqd_.syncQuickDrawFromPort(currentPort_);
    }
}

void PPCToolbox::handleGrowWindow() {
    uint32_t winPtr  = argU32(0);
    MacPoint startPt = unpackPoint(argU32(1));
    uint32_t bBoxPtr = argU32(2);

    PPCWindow* w = findWindow(winPtr);
    if (!w) {
        if (growTrack_.active && growTrack_.outlineDrawn) {
            drawGrowOutlineXOR(growTrack_.outlineRect, growTrack_.procID);
        }
        growTrack_ = GrowTrackState{};
        retU32(0u);
        return;
    }

    // Consume an already-queued mouseUp (e.g. fast click-and-release within one frame)
    if (mouseBtnDown_) {
        for (auto it = events_.begin(); it != events_.end(); ++it) {
            if (it->what == 2u) { // mouseUp
                mousePos_ = it->where;
                mouseBtnDown_ = false;
                events_.erase(it);
                break;
            }
        }
    }

    // Respect bBox {minH(top), minW(left), maxH(bottom), maxW(right)} and screen limits
    int scrMaxW = std::max(16, static_cast<int>(mem_.screenWidth())  - static_cast<int>(w->contentRect.left));
    int scrMaxH = std::max(16, static_cast<int>(mem_.screenHeight()) - static_cast<int>(w->contentRect.top));
    int minH = 32;
    int minW = 32;
    int maxH = scrMaxH;
    int maxW = scrMaxW;
    if (bBoxPtr != 0u) {
        MacRect bBox = mem_.readRect(bBoxPtr);
        if (bBox.top > 0)    minH = bBox.top;
        if (bBox.left > 0)   minW = bBox.left;
        if (bBox.bottom > 0) maxH = std::min<int>(bBox.bottom, scrMaxH);
        if (bBox.right > 0)  maxW = std::min<int>(bBox.right,  scrMaxW);
    }
    minW = std::clamp(minW, 16, scrMaxW);
    minH = std::clamp(minH, 16, scrMaxH);
    maxW = std::max(minW, maxW);
    maxH = std::max(minH, maxH);

    int origW = w->contentRect.width();
    int origH = w->contentRect.height();
    int dh = static_cast<int>(mousePos_.h) - static_cast<int>(startPt.h);
    int dv = static_cast<int>(mousePos_.v) - static_cast<int>(startPt.v);
    int newW = std::clamp(origW + dh, minW, maxW);
    int newH = std::clamp(origH + dv, minH, maxH);

    MacRect previewRect = {
        w->contentRect.top,
        w->contentRect.left,
        static_cast<int16_t>(w->contentRect.top  + newH),
        static_cast<int16_t>(w->contentRect.left + newW)
    };

    if (mouseBtnDown_) {
        if (growTrack_.active && growTrack_.outlineDrawn) {
            if (growTrack_.outlineRect.top    != previewRect.top    ||
                growTrack_.outlineRect.left   != previewRect.left   ||
                growTrack_.outlineRect.bottom != previewRect.bottom ||
                growTrack_.outlineRect.right  != previewRect.right) {
                drawGrowOutlineXOR(growTrack_.outlineRect, growTrack_.procID);
                growTrack_.outlineDrawn = false;
            }
        }
        if (!growTrack_.outlineDrawn) {
            growTrack_.active       = true;
            growTrack_.windowPtr    = winPtr;
            growTrack_.procID       = w->procID;
            growTrack_.outlineRect  = previewRect;
            growTrack_.outlineDrawn = true;
            drawGrowOutlineXOR(growTrack_.outlineRect, growTrack_.procID);
        }
        // Cooperative yield: rewind PC to the import stub's `sc` so next frame re-enters GrowWindow
        cpu_.pc -= 4u;
        cpu_.yieldRequested = true;
        return;
    }

    // Mouse released: erase XOR preview outline and consume trailing mouseUp event
    if (growTrack_.active && growTrack_.outlineDrawn) {
        drawGrowOutlineXOR(growTrack_.outlineRect, growTrack_.procID);
    }
    growTrack_ = GrowTrackState{};

    for (auto it = events_.begin(); it != events_.end(); ++it) {
        if (it->what == 2u) {
            events_.erase(it);
            break;
        }
    }

    if (newW == origW && newH == origH) {
        retU32(0u);
    } else {
        retU32((static_cast<uint32_t>(static_cast<uint16_t>(newH)) << 16) |
                static_cast<uint32_t>(static_cast<uint16_t>(newW)));
    }
}

void PPCToolbox::moveWindowInternal(uint32_t winPtr, int16_t h, int16_t v, bool bringFront) {
    PPCWindow* w = findWindow(winPtr);
    if (!w) return;
    MacRect oldContent = w->contentRect;
    int16_t ww = static_cast<int16_t>(w->contentRect.width());
    int16_t wh = static_cast<int16_t>(w->contentRect.height());
    int bp = w->procID & 0x0F;
    int16_t titleH = (w->procID < 16 && (bp == 1 || bp == 2 || bp == 3)) ? 0 : 19;

    w->contentRect = {v, h, static_cast<int16_t>(v + wh), static_cast<int16_t>(h + ww)};
    if (auto* d = findDialog(winPtr)) d->bounds = w->contentRect;

    MacRect pr = mem_.readRect(w->ptr + 16u);
    MacRect lb = {
        static_cast<int16_t>(pr.top  - v),
        static_cast<int16_t>(pr.left - h),
        static_cast<int16_t>(pr.top  - v + static_cast<int>(mem_.screenHeight())),
        static_cast<int16_t>(pr.left - h + static_cast<int>(mem_.screenWidth()))
    };
    cqd_.setPortBounds(w->ptr, lb);

    MacRect strucRect = {
        static_cast<int16_t>(w->contentRect.top - titleH),
        static_cast<int16_t>(w->contentRect.left - 1),
        static_cast<int16_t>(w->contentRect.bottom + 1),
        static_cast<int16_t>(w->contentRect.right + 1)
    };
    if (uint32_t sr = mem_.read32(w->ptr + 114u)) setRegionRect(sr, strucRect);
    if (uint32_t cr = mem_.read32(w->ptr + 118u)) setRegionRect(cr, w->contentRect);

    if (bringFront) {
        for (size_t i = 0; i < windows_.size(); ++i) {
            if (windows_[i].ptr == winPtr && i + 1u < windows_.size()) {
                for (auto it = windows_.rbegin(); it != windows_.rend(); ++it) {
                    if (it->visible && it->hilited && it->ptr != winPtr) {
                        it->hilited = false;
                        mem_.write8(it->ptr + 111u, 0u);
                        break;
                    }
                }
                PPCWindow tmp = windows_[i];
                tmp.hilited = true;
                mem_.write8(tmp.ptr + 111u, 1u);
                windows_.erase(windows_.begin() + static_cast<ptrdiff_t>(i));
                windows_.push_back(tmp);
                mem_.write32(lm::WindowList, windows_.back().ptr);
                break;
            }
        }
        w = findWindow(winPtr);
    }

    if (w && w->visible) {
        qd_.clearTargetSurface();
        uint16_t mbarH = mem_.read16(lm::MBarHeight);
        qd_.setClipRect({static_cast<int16_t>(mbarH), 0,
                         static_cast<int16_t>(mem_.screenHeight()),
                         static_cast<int16_t>(mem_.screenWidth())});
        qd_.setOrigin(0, 0);
        qd_.setForeColor({0, 0, 0});
        qd_.setBackColor({255, 255, 255});
        MacRect oldOuter = {
            std::max<int16_t>(static_cast<int16_t>(mbarH), static_cast<int16_t>(oldContent.top - titleH - 1)),
            static_cast<int16_t>(oldContent.left - 2),
            static_cast<int16_t>(oldContent.bottom + 3),
            static_cast<int16_t>(oldContent.right + 3)
        };
        qd_.fillRect(oldOuter, QuickDraw::PAT_GRAY);
        PPCWindow* fw = frontWindow();
        for (const auto& ow : windows_) {
            if (!ow.visible || ow.ptr == w->ptr) continue;
            drawWindowChrome(ow, &ow == fw, false);
        }
        w->needsUpdate = true;
        drawWindowChrome(*w, fw == w, true);
        w->frameDrawn = true;
    }
    if (currentPort_) cqd_.syncQuickDrawFromPort(currentPort_);
}

void PPCToolbox::handleDragWindow() {
    uint32_t winPtr    = argU32(0);
    MacPoint startPt   = unpackPoint(argU32(1));
    uint32_t boundsPtr = argU32(2);

    PPCWindow* w = findWindow(winPtr);
    if (!w) {
        if (dragTrack_.active && dragTrack_.outlineDrawn) {
            drawGrowOutlineXOR(dragTrack_.outlineRect, dragTrack_.procID, false);
        }
        dragTrack_ = GrowTrackState{};
        return;
    }

    if (mouseBtnDown_) {
        for (auto it = events_.begin(); it != events_.end(); ++it) {
            if (it->what == 2u) {
                mousePos_ = it->where;
                mouseBtnDown_ = false;
                events_.erase(it);
                break;
            }
        }
    }

    int bp = w->procID & 0x0F;
    int16_t titleH = (w->procID < 16 && (bp == 1 || bp == 2 || bp == 3)) ? 0 : 19;
    int16_t mbarH  = static_cast<int16_t>(mem_.read16(lm::MBarHeight));
    int scrW = static_cast<int>(mem_.screenWidth());
    int scrH = static_cast<int>(mem_.screenHeight());

    int dh = static_cast<int>(mousePos_.h) - static_cast<int>(startPt.h);
    int dv = static_cast<int>(mousePos_.v) - static_cast<int>(startPt.v);
    int newLeft = static_cast<int>(w->contentRect.left) + dh;
    int newTop  = static_cast<int>(w->contentRect.top)  + dv;

    int minTop = mbarH + titleH;
    int maxTop = scrH - 16;
    int minLeft = -(w->contentRect.width() - 24);
    int maxLeft = scrW - 24;
    if (boundsPtr != 0u) {
        MacRect b = mem_.readRect(boundsPtr);
        if (!b.empty()) {
            minTop  = std::max<int>(minTop, b.top + titleH);
            maxTop  = std::min<int>(maxTop, b.bottom);
            minLeft = std::max<int>(minLeft, b.left - w->contentRect.width() + 24);
            maxLeft = std::min<int>(maxLeft, b.right);
        }
    }
    if (maxTop < minTop) maxTop = minTop;
    if (maxLeft < minLeft) maxLeft = minLeft;
    newLeft = std::clamp(newLeft, minLeft, maxLeft);
    newTop  = std::clamp(newTop,  minTop,  maxTop);

    MacRect previewRect = {
        static_cast<int16_t>(newTop),
        static_cast<int16_t>(newLeft),
        static_cast<int16_t>(newTop  + w->contentRect.height()),
        static_cast<int16_t>(newLeft + w->contentRect.width())
    };

    if (mouseBtnDown_) {
        if (dragTrack_.active && dragTrack_.outlineDrawn) {
            if (dragTrack_.outlineRect.top    != previewRect.top    ||
                dragTrack_.outlineRect.left   != previewRect.left   ||
                dragTrack_.outlineRect.bottom != previewRect.bottom ||
                dragTrack_.outlineRect.right  != previewRect.right) {
                drawGrowOutlineXOR(dragTrack_.outlineRect, dragTrack_.procID, false);
                dragTrack_.outlineDrawn = false;
            }
        }
        if (!dragTrack_.outlineDrawn) {
            dragTrack_.active       = true;
            dragTrack_.windowPtr    = winPtr;
            dragTrack_.procID       = w->procID;
            dragTrack_.outlineRect  = previewRect;
            dragTrack_.outlineDrawn = true;
            drawGrowOutlineXOR(dragTrack_.outlineRect, dragTrack_.procID, false);
        }
        cpu_.pc -= 4u;
        cpu_.yieldRequested = true;
        return;
    }

    if (dragTrack_.active && dragTrack_.outlineDrawn) {
        drawGrowOutlineXOR(dragTrack_.outlineRect, dragTrack_.procID, false);
    }
    dragTrack_ = GrowTrackState{};

    for (auto it = events_.begin(); it != events_.end(); ++it) {
        if (it->what == 2u) { events_.erase(it); break; }
    }

    bool cmdHeld = (curModifiers_ & 0x0100u) != 0u;
    if (newLeft != w->contentRect.left || newTop != w->contentRect.top) {
        moveWindowInternal(winPtr, static_cast<int16_t>(newLeft), static_cast<int16_t>(newTop), !cmdHeld);
    } else if (!cmdHeld) {
        // Click on title bar without moving still selects the window
        for (size_t i = 0; i < windows_.size(); ++i) {
            if (windows_[i].ptr == winPtr && i + 1u < windows_.size()) {
                moveWindowInternal(winPtr, w->contentRect.left, w->contentRect.top, true);
                break;
            }
        }
    }
}

void PPCToolbox::handleTrackBox() {
    uint32_t winPtr  = argU32(0);
    MacPoint startPt = unpackPoint(argU32(1));
    int16_t partCode = argI16(2);
    PPCWindow* w = findWindow(winPtr);
    if (!w || !windowHasZoomBox(w->procID)) {
        boxTrack_ = BoxTrackState{};
        retBool(false);
        return;
    }
    if (mouseBtnDown_) {
        for (auto it = events_.begin(); it != events_.end(); ++it) {
            if (it->what == 2u) {
                mousePos_ = it->where;
                mouseBtnDown_ = false;
                events_.erase(it);
                break;
            }
        }
    }
    if (mouseBtnDown_) {
        boxTrack_.active    = true;
        boxTrack_.windowPtr = winPtr;
        boxTrack_.partCode  = partCode;
        cpu_.pc -= 4u;
        cpu_.yieldRequested = true;
        return;
    }
    MacPoint checkPt = boxTrack_.active ? mousePos_ : startPt;
    boxTrack_ = BoxTrackState{};
    for (auto it = events_.begin(); it != events_.end(); ++it) {
        if (it->what == 2u) { events_.erase(it); break; }
    }
    retBool(windowZoomRect(*w).contains(checkPt.h, checkPt.v));
}

void PPCToolbox::zoomWindowInternal(uint32_t winPtr, int16_t partCode, bool bringFront) {
    PPCWindow* w = findWindow(winPtr);
    if (!w) return;
    uint32_t wStateH = mem_.read32(w->ptr + 130u);
    MacRect userState = w->contentRect;
    uint16_t mbarH = mem_.read16(lm::MBarHeight);
    MacRect stdState = {
        static_cast<int16_t>(mbarH + 22), 4,
        static_cast<int16_t>(mem_.screenHeight() - 4),
        static_cast<int16_t>(mem_.screenWidth() - 4)
    };
    if (wStateH) {
        uint32_t ws = mem_.derefHandle(wStateH);
        if (ws) {
            MacRect us = mem_.readRect(ws + 0u);
            MacRect ss = mem_.readRect(ws + 8u);
            if (!us.empty()) userState = us;
            if (!ss.empty()) stdState  = ss;
        }
    }
    MacRect target = w->contentRect;
    if (partCode == 8) { // inZoomOut -> switch to stdState
        if (wStateH && mem_.derefHandle(wStateH)) {
            mem_.writeRect(mem_.derefHandle(wStateH) + 0u, w->contentRect);
        }
        target = stdState;
        w->zoomed = true;
    } else if (partCode == 7) { // inZoomIn -> restore userState
        target = userState;
        w->zoomed = false;
    } else {
        return;
    }
    if (target.empty()) return;
    moveWindowInternal(winPtr, target.left, target.top, bringFront);
    sizeWindowInternal(winPtr, static_cast<int16_t>(target.width()),
                       static_cast<int16_t>(target.height()), true);
}

void PPCToolbox::saveScreenRect(const MacRect& r, MacRect& outClamped,
                                std::vector<uint8_t>& outPixels, std::vector<uint8_t>& outBits1) {
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    outClamped = {
        static_cast<int16_t>(std::clamp<int>(r.top, 0, sh)),
        static_cast<int16_t>(std::clamp<int>(r.left, 0, sw)),
        static_cast<int16_t>(std::clamp<int>(r.bottom, 0, sh)),
        static_cast<int16_t>(std::clamp<int>(r.right, 0, sw))
    };
    outPixels.clear();
    outBits1.clear();
    if (outClamped.empty()) return;
    int w = outClamped.width();
    int h = outClamped.height();

    if (mem_.indexedColorMode()) {
        int rb = mem_.activeScreenRowBytes();
        const uint8_t* vram = mem_.vram();
        outPixels.resize(static_cast<size_t>(w * h));
        for (int y = 0; y < h; ++y) {
            std::memcpy(outPixels.data() + static_cast<size_t>(y * w),
                        vram + (outClamped.top + y) * rb + outClamped.left,
                        static_cast<size_t>(w));
        }
    } else {
        const uint8_t* cfb = qd_.colorFramebuffer();
        outPixels.resize(static_cast<size_t>(w * h * 3));
        outBits1.resize(static_cast<size_t>(w * h));
        for (int y = 0; y < h; ++y) {
            int gy = outClamped.top + y;
            for (int x = 0; x < w; ++x) {
                int gx = outClamped.left + x;
                outBits1[static_cast<size_t>(y * w + x)] = qd_.getPixelGlobal(gx, gy) ? 1u : 0u;
                size_t si = static_cast<size_t>((gy * sw + gx) * 3);
                size_t di = static_cast<size_t>((y * w + x) * 3);
                outPixels[di + 0] = cfb[si + 0];
                outPixels[di + 1] = cfb[si + 1];
                outPixels[di + 2] = cfb[si + 2];
            }
        }
    }
}

void PPCToolbox::restoreScreenRect(const MacRect& r, const std::vector<uint8_t>& pixels,
                                   const std::vector<uint8_t>& bits1) {
    if (r.empty() || pixels.empty()) return;
    int w = r.width();
    int h = r.height();
    if (mem_.indexedColorMode()) {
        if (pixels.size() < static_cast<size_t>(w * h)) return;
        int rb = mem_.activeScreenRowBytes();
        uint8_t* vram = mem_.vram();
        for (int y = 0; y < h; ++y) {
            std::memcpy(vram + (r.top + y) * rb + r.left,
                        pixels.data() + static_cast<size_t>(y * w),
                        static_cast<size_t>(w));
        }
        mem_.markVramDirty();
    } else {
        if (pixels.size() < static_cast<size_t>(w * h * 3) || bits1.size() < static_cast<size_t>(w * h)) return;
        GrafState saved = qd_.state();
        PortSurface savedSurf = qd_.targetSurface();
        qd_.clearTargetSurface();
        qd_.resetClip();
        qd_.setOrigin(0, 0);
        for (int y = 0; y < h; ++y) {
            int gy = r.top + y;
            for (int x = 0; x < w; ++x) {
                int gx = r.left + x;
                qd_.setPixelGlobal(gx, gy, bits1[static_cast<size_t>(y * w + x)] != 0u);
                if (qd_.colorMode()) {
                    size_t si = static_cast<size_t>((y * w + x) * 3);
                    qd_.setPixelRGBGlobal(gx, gy, {pixels[si], pixels[si + 1], pixels[si + 2]});
                }
            }
        }
        qd_.setTargetSurface(savedSurf);
        qd_.state() = saved;
        mem_.markDisplayDirty();
    }
}

MacRect PPCToolbox::computeDropdownRect(const PPCMenu& m, int16_t left, int16_t top) const {
    int maxW = 88;
    for (const auto& it : m.items) {
        if (it.isSeparator) continue;
        int w = BitmapFonts::stringWidth(FONT_CHICAGO, it.text, 0) + 28 + (it.cmdKey ? 24 : 0);
        if (w > maxW) maxW = w;
    }
    int h = std::max<int>(18, static_cast<int>(m.items.size()) * 16 + 4);
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    int l = std::clamp<int>(left, 2, std::max(2, sw - maxW - 4));
    int t = std::clamp<int>(top,  0, std::max(0, sh - h - 4));
    return {static_cast<int16_t>(t), static_cast<int16_t>(l),
            static_cast<int16_t>(std::min(sh - 3, t + h)),
            static_cast<int16_t>(std::min(sw - 3, l + maxW))};
}

void PPCToolbox::drawMenuDropdown(const PPCMenu& m, const MacRect& box, int hoverItem) {
    GrafState saved = qd_.state();
    PortSurface savedSurf = qd_.targetSurface();
    qd_.clearTargetSurface();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    qd_.setForeColor({0, 0, 0});
    qd_.setBackColor({255, 255, 255});

    // Classic Mac 2px right & bottom drop shadow
    qd_.fillRect({static_cast<int16_t>(box.top + 3), box.right,
                  static_cast<int16_t>(box.bottom + 2), static_cast<int16_t>(box.right + 2)},
                 QuickDraw::PAT_BLACK);
    qd_.fillRect({box.bottom, static_cast<int16_t>(box.left + 3),
                  static_cast<int16_t>(box.bottom + 2), static_cast<int16_t>(box.right + 2)},
                 QuickDraw::PAT_BLACK);
    qd_.fillRect(box, QuickDraw::PAT_WHITE);
    qd_.frameRect(box);

    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txSize = 12;
    qd_.state().txMode = srcOr;

    for (size_t i = 0; i < m.items.size(); ++i) {
        const auto& it = m.items[i];
        int rowTop = box.top + 2 + static_cast<int>(i) * 16;
        if (rowTop + 16 > box.bottom) break;
        MacRect rowR = {static_cast<int16_t>(rowTop), static_cast<int16_t>(box.left + 1),
                        static_cast<int16_t>(rowTop + 16), static_cast<int16_t>(box.right - 1)};
        if (it.isSeparator) {
            qd_.fillRect({static_cast<int16_t>(rowTop + 7), static_cast<int16_t>(box.left + 1),
                          static_cast<int16_t>(rowTop + 8), static_cast<int16_t>(box.right - 1)},
                         QuickDraw::PAT_GRAY);
            continue;
        }
        bool hi = (static_cast<int>(i + 1) == hoverItem) && it.enabled;
        if (hi) {
            qd_.fillRect(rowR, QuickDraw::PAT_BLACK);
            qd_.setForeColor({255, 255, 255});
        } else if (!it.enabled) {
            qd_.setForeColor({136, 136, 136});
        } else {
            qd_.setForeColor({0, 0, 0});
        }
        if (it.checked || it.markChar != 0) {
            char mk[2] = {it.markChar ? static_cast<char>(it.markChar) : '*', '\0'};
            if (static_cast<uint8_t>(mk[0]) == 0x12u) mk[0] = '*';
            qd_.drawStringAt(static_cast<int16_t>(box.left + 4), static_cast<int16_t>(rowTop + 12), mk);
        }
        qd_.drawStringAt(static_cast<int16_t>(box.left + 16), static_cast<int16_t>(rowTop + 12), it.text);
        if (it.cmdKey != 0) {
            std::string ks = std::string("^") + it.cmdKey;
            qd_.drawStringAt(static_cast<int16_t>(box.right - 22), static_cast<int16_t>(rowTop + 12), ks);
        }
    }

    qd_.setTargetSurface(savedSurf);
    qd_.state() = saved;
    if (currentPort_) cqd_.syncQuickDrawFromPort(currentPort_);
}

int PPCToolbox::hitTestMenuItem(const PPCMenu& m, const MacRect& box, MacPoint pt) const {
    if (!box.contains(pt.h, pt.v)) return 0;
    int relY = pt.v - (box.top + 2);
    if (relY < 0) return 0;
    int idx = relY / 16;
    if (idx < 0 || static_cast<size_t>(idx) >= m.items.size()) return 0;
    const auto& it = m.items[static_cast<size_t>(idx)];
    if (it.isSeparator || !it.enabled) return 0;
    return idx + 1;
}

void PPCToolbox::handleMenuSelect() {
    MacPoint startPt = unpackPoint(argU32(0));
    uint16_t mbarH = mem_.read16(lm::MBarHeight);
    if (mbarH == 0u) mbarH = 20u;

    if (mouseBtnDown_) {
        for (auto it = events_.begin(); it != events_.end(); ++it) {
            if (it->what == 2u) {
                mousePos_ = it->where;
                mouseBtnDown_ = false;
                events_.erase(it);
                break;
            }
        }
    }

    auto slots = computeMenuBarSlots();
    auto findSlotAt = [&](int16_t h) -> const MenuBarSlot* {
        for (const auto& sl : slots) {
            if (h >= sl.rect.left && h < sl.rect.right) return &sl;
        }
        return nullptr;
    };

    auto isAppleMenu = [](const PPCMenu& m) -> bool {
        return (!m.title.empty() && static_cast<uint8_t>(m.title[0]) == 0x14u) ||
               m.title == "@" || m.menuID == 128;
    };
    auto effectiveMenu = [&](const PPCMenu& m) -> PPCMenu {
        if (!immersiveMode_ || !isAppleMenu(m)) return m;
        PPCMenu copy = m;
        bool hasExit = false;
        for (const auto& it : copy.items) {
            if (it.text == "Exit Immersive Mode") { hasExit = true; break; }
        }
        if (!hasExit) {
            PPCMenuItem sep;
            sep.text = "-";
            sep.isSeparator = true;
            sep.enabled = false;
            copy.items.push_back(sep);
            PPCMenuItem exitIt;
            exitIt.text = "Exit Immersive Mode";
            exitIt.enabled = true;
            copy.items.push_back(exitIt);
        }
        return copy;
    };

    auto openSlot = [&](const MenuBarSlot& sl) {
        if (menuTrack_.active && menuTrack_.openMenuH != 0u) {
            restoreScreenRect(menuTrack_.savedRect, menuTrack_.savedPixels, menuTrack_.savedBits1);
        }
        PPCMenu* m = findMenuByHandle(sl.handle);
        if (!m) { menuTrack_ = MenuTrackState{}; return; }
        PPCMenu eff = effectiveMenu(*m);
        menuTrack_.active     = true;
        menuTrack_.isPopup    = false;
        menuTrack_.openMenuH  = sl.handle;
        menuTrack_.openMenuID = sl.menuID;
        menuTrack_.popupRect  = computeDropdownRect(eff, sl.rect.left, static_cast<int16_t>(mbarH));
        menuTrack_.hoverItem  = -1;
        MacRect saveBox = {
            menuTrack_.popupRect.top, menuTrack_.popupRect.left,
            static_cast<int16_t>(menuTrack_.popupRect.bottom + 3),
            static_cast<int16_t>(menuTrack_.popupRect.right + 3)
        };
        saveScreenRect(saveBox, menuTrack_.savedRect, menuTrack_.savedPixels, menuTrack_.savedBits1);
        hilitedMenuID_ = sl.menuID;
        drawAppMenuBar();
    };

    if (!menuTrack_.active) {
        const MenuBarSlot* sl = findSlotAt(startPt.h);
        if (!sl) sl = findSlotAt(mousePos_.h);
        if (!sl) {
            retU32(0u);
            return;
        }
        openSlot(*sl);
    } else if (mouseBtnDown_ && mousePos_.v < static_cast<int16_t>(mbarH)) {
        if (const MenuBarSlot* sl = findSlotAt(mousePos_.h); sl && sl->handle != menuTrack_.openMenuH) {
            openSlot(*sl);
        }
    }

    PPCMenu* curMenu = findMenuByHandle(menuTrack_.openMenuH);
    if (!curMenu) {
        menuTrack_ = MenuTrackState{};
        hilitedMenuID_ = 0;
        drawAppMenuBar();
        retU32(0u);
        return;
    }

    PPCMenu effCur = effectiveMenu(*curMenu);
    int hover = hitTestMenuItem(effCur, menuTrack_.popupRect, mousePos_);
    if (mouseBtnDown_) {
        if (hover != menuTrack_.hoverItem) {
            menuTrack_.hoverItem = hover;
            drawMenuDropdown(effCur, menuTrack_.popupRect, hover);
        }
        cpu_.pc -= 4u;
        cpu_.yieldRequested = true;
        return;
    }

    // Released: restore framebuffer behind dropdown & return (menuID << 16) | item
    restoreScreenRect(menuTrack_.savedRect, menuTrack_.savedPixels, menuTrack_.savedBits1);
    int16_t chosenMenuID = menuTrack_.openMenuID;
    bool choseExitImmersive = (immersiveMode_ && isAppleMenu(*curMenu) &&
                               hover == static_cast<int>(effCur.items.size()) &&
                               hover > static_cast<int>(curMenu->items.size()));
    menuTrack_ = MenuTrackState{};
    for (auto it = events_.begin(); it != events_.end(); ++it) {
        if (it->what == 2u) { events_.erase(it); break; }
    }
    if (choseExitImmersive) {
        hilitedMenuID_ = 0;
        drawAppMenuBar();
        retU32(0u);
        if (onExitImmersive) onExitImmersive();
    } else if (hover > 0) {
        hilitedMenuID_ = chosenMenuID;
        drawAppMenuBar();
        retU32((static_cast<uint32_t>(static_cast<uint16_t>(chosenMenuID)) << 16) |
                static_cast<uint32_t>(hover));
    } else {
        hilitedMenuID_ = 0;
        drawAppMenuBar();
        retU32(0u);
    }
}

void PPCToolbox::handlePopUpMenuSelect() {
    uint32_t menuH    = argU32(0);
    int16_t  top      = argI16(1);
    int16_t  left     = argI16(2);
    int16_t  popItem  = argI16(3);

    PPCMenu* m = findMenuByHandle(menuH);
    if (!m) {
        retU32(0u);
        return;
    }

    if (mouseBtnDown_) {
        for (auto it = events_.begin(); it != events_.end(); ++it) {
            if (it->what == 2u) {
                mousePos_ = it->where;
                mouseBtnDown_ = false;
                events_.erase(it);
                break;
            }
        }
    }

    if (!menuTrack_.active) {
        int itemShift = (popItem > 1) ? ((popItem - 1) * 16) : 0;
        int16_t boxTop = static_cast<int16_t>(top - itemShift);
        menuTrack_.active     = true;
        menuTrack_.isPopup    = true;
        menuTrack_.openMenuH  = menuH;
        menuTrack_.openMenuID = m->menuID;
        menuTrack_.popupRect  = computeDropdownRect(*m, left, boxTop);
        menuTrack_.hoverItem  = -1;
        MacRect saveBox = {
            menuTrack_.popupRect.top, menuTrack_.popupRect.left,
            static_cast<int16_t>(menuTrack_.popupRect.bottom + 3),
            static_cast<int16_t>(menuTrack_.popupRect.right + 3)
        };
        saveScreenRect(saveBox, menuTrack_.savedRect, menuTrack_.savedPixels, menuTrack_.savedBits1);
    }

    int hover = hitTestMenuItem(*m, menuTrack_.popupRect, mousePos_);
    if (mouseBtnDown_) {
        if (hover != menuTrack_.hoverItem) {
            menuTrack_.hoverItem = hover;
            drawMenuDropdown(*m, menuTrack_.popupRect, hover);
        }
        cpu_.pc -= 4u;
        cpu_.yieldRequested = true;
        return;
    }

    restoreScreenRect(menuTrack_.savedRect, menuTrack_.savedPixels, menuTrack_.savedBits1);
    int16_t chosenMenuID = menuTrack_.openMenuID;
    menuTrack_ = MenuTrackState{};
    for (auto it = events_.begin(); it != events_.end(); ++it) {
        if (it->what == 2u) { events_.erase(it); break; }
    }
    if (hover > 0) {
        retU32((static_cast<uint32_t>(static_cast<uint16_t>(chosenMenuID)) << 16) |
                static_cast<uint32_t>(hover));
    } else {
        retU32(0u);
    }
}

int16_t PPCToolbox::hitTestControlPart(const PPCControl& c, MacPoint localPt) const {
    if (!c.visible || !c.active || c.hilite == 255 || !c.rect.contains(localPt.h, localPt.v)) return 0;
    if (isScrollbarControl(c)) {
        int range = std::max<int>(0, c.maxVal - c.minVal);
        int pos = std::clamp<int>(c.value - c.minVal, 0, range);
        bool horiz = (c.rect.width() > c.rect.height());
        if (!horiz) {
            auto g = QuickDraw::computeVScrollBar(c.rect, pos, range, std::max(1, range / 5));
            if (g.upBtn.contains(localPt.h, localPt.v))   return 20; // inUpButton
            if (g.downBtn.contains(localPt.h, localPt.v)) return 21; // inDownButton
            if (!g.thumb.empty() && g.thumb.contains(localPt.h, localPt.v)) return 129; // inThumb
            if (!g.thumb.empty() && localPt.v < g.thumb.top) return 22; // inPageUp
            return 23; // inPageDown
        } else {
            int w = c.rect.width();
            int arrowW = std::min(16, std::max(8, w / 3));
            if (localPt.h < c.rect.left + arrowW)  return 20;
            if (localPt.h >= c.rect.right - arrowW) return 21;
            int trackL = c.rect.left + arrowW;
            int trackW = std::max(1, (c.rect.right - arrowW) - trackL);
            int thumbW = std::clamp(trackW / 5, 16, std::max(16, trackW - 2));
            int thumbRange = std::max(0, trackW - thumbW);
            int thumbL = trackL + (range > 0 ? (pos * thumbRange + range / 2) / range : 0);
            if (localPt.h >= thumbL && localPt.h < thumbL + thumbW) return 129;
            return (localPt.h < thumbL) ? 22 : 23;
        }
    }
    if (isPopupMenuControl(c)) return 2; // kControlMenuPart
    int baseProc = c.procID & 0x0F;
    if (baseProc == 1 || baseProc == 2) return 11; // inCheckBox
    return 10; // inButton
}

void PPCToolbox::handleTrackControl() {
    uint32_t ctlH      = argU32(0);
    MacPoint startPt   = unpackPoint(argU32(1));
    uint32_t actionUPP = argU32(2);

    PPCControl* c = findControlByHandle(ctlH);
    if (!c || !c->visible || !c->active || c->hilite == 255) {
        ctrlTrack_ = ControlTrackState{};
        retI16(0);
        return;
    }

    if (mouseBtnDown_) {
        for (auto it = events_.begin(); it != events_.end(); ++it) {
            if (it->what == 2u) {
                mousePos_ = it->where;
                mouseBtnDown_ = false;
                events_.erase(it);
                break;
            }
        }
    }

    if (isPopupMenuControl(*c)) { trackPopupControl(*c, ctlH); return; }

    // Convert global mousePos_ into control's owning window local coordinates
    MacPoint curLocal = mousePos_;
    if (PPCWindow* w = findWindow(c->windowPtr)) {
        curLocal.h = static_cast<int16_t>(mousePos_.h - w->contentRect.left);
        curLocal.v = static_cast<int16_t>(mousePos_.v - w->contentRect.top);
    }

    if (!ctrlTrack_.active) {
        int16_t initPart = hitTestControlPart(*c, startPt);
        if (initPart == 0) {
            retI16(0);
            return;
        }
        ctrlTrack_.active       = true;
        ctrlTrack_.ctrlHandle   = ctlH;
        ctrlTrack_.initialPart  = initPart;
        ctrlTrack_.tickCount    = 0;
        ctrlTrack_.thumbGrabOff = 0;
        if (initPart == 129 && isScrollbarControl(*c)) {
            int range = std::max<int>(0, c->maxVal - c->minVal);
            int pos   = std::clamp<int>(c->value - c->minVal, 0, range);
            bool horiz = (c->rect.width() > c->rect.height());
            if (!horiz) {
                auto g = QuickDraw::computeVScrollBar(c->rect, pos, range, std::max(1, range / 5));
                if (!g.thumb.empty()) ctrlTrack_.thumbGrabOff = startPt.v - g.thumb.top;
            } else {
                int arrowW = std::min(16, std::max(8, c->rect.width() / 3));
                int trackL = c->rect.left + arrowW;
                int trackW = std::max(1, (c->rect.right - arrowW) - trackL);
                int thumbW = std::clamp(trackW / 5, 16, std::max(16, trackW - 2));
                int thumbRange = std::max(0, trackW - thumbW);
                int thumbL = trackL + (range > 0 ? (pos * thumbRange + range / 2) / range : 0);
                ctrlTrack_.thumbGrabOff = startPt.h - thumbL;
            }
        }
    }

    int16_t initPart = ctrlTrack_.initialPart;
    int16_t curPart  = hitTestControlPart(*c, curLocal);
    uint32_t effAction = (actionUPP == 0xFFFFFFFFu) ? c->actionProc : actionUPP;

    auto invokeAction = [&](int16_t part) {
        if (!effAction || effAction == 0xFFFFFFFFu) return;
        uint32_t tvec = resolveUPPToTVector(effAction);
        if (tvec != 0u) {
            uint32_t cbArgs[2] = {ctlH, static_cast<uint32_t>(static_cast<uint16_t>(part))};
            cpu_.callTVector(tvec, cbArgs, 2u);
        } else if (m68kCallBridge_) {
            uint32_t proc68k = 0u, pInfo = 0u;
            if (resolveUPPToM68k(effAction, 0x000002C0u, proc68k, pInfo)) {
                uint32_t cbArgs[2] = {ctlH, static_cast<uint32_t>(static_cast<uint16_t>(part))};
                m68kCallBridge_(proc68k, pInfo, cbArgs, 2);
            }
        }
    };

    if (initPart == 129 && isScrollbarControl(*c)) {
        // Live scrollbar thumb drag: update value proportionally along track!
        int range = std::max<int>(0, c->maxVal - c->minVal);
        if (range > 0) {
            bool horiz = (c->rect.width() > c->rect.height());
            int newVal = c->value;
            if (!horiz) {
                auto g = QuickDraw::computeVScrollBar(c->rect, c->value - c->minVal, range, std::max(1, range / 5));
                if (g.thumbRange > 0) {
                    int desiredTop = curLocal.v - ctrlTrack_.thumbGrabOff;
                    int rel = std::clamp(desiredTop - g.track.top, 0, g.thumbRange);
                    newVal = c->minVal + (rel * range + g.thumbRange / 2) / g.thumbRange;
                }
            } else {
                int arrowW = std::min(16, std::max(8, c->rect.width() / 3));
                int trackL = c->rect.left + arrowW;
                int trackW = std::max(1, (c->rect.right - arrowW) - trackL);
                int thumbW = std::clamp(trackW / 5, 16, std::max(16, trackW - 2));
                int thumbRange = std::max(0, trackW - thumbW);
                if (thumbRange > 0) {
                    int desiredL = curLocal.h - ctrlTrack_.thumbGrabOff;
                    int rel = std::clamp(desiredL - trackL, 0, thumbRange);
                    newVal = c->minVal + (rel * range + thumbRange / 2) / thumbRange;
                }
            }
            newVal = std::clamp<int>(newVal, c->minVal, c->maxVal);
            if (newVal != c->value) {
                c->value = static_cast<int16_t>(newVal);
                syncControlRecordToRam(*c);
                drawControl(*c);
            }
        }
        if (effAction) invokeAction(129);
        if (mouseBtnDown_) {
            ++ctrlTrack_.tickCount;
            cpu_.pc -= 4u;
            cpu_.yieldRequested = true;
            return;
        }
        ctrlTrack_ = ControlTrackState{};
        for (auto it = events_.begin(); it != events_.end(); ++it) {
            if (it->what == 2u) { events_.erase(it); break; }
        }
        retI16(129);
        return;
    }

    if (initPart >= 20 && initPart <= 23 && isScrollbarControl(*c)) {
        // Scrollbar arrow / page repeat: invoke PPC actionProc (or auto-step value if no actionProc)
        bool shouldFire = (curPart == initPart) && (ctrlTrack_.tickCount == 0 || (ctrlTrack_.tickCount % 3 == 0));
        if (shouldFire) {
            if (effAction) {
                invokeAction(initPart);
                // Refresh control pointer in case callback resized controls_
                c = findControlByHandle(ctlH);
                if (c) syncControlRecordToRam(*c);
            } else {
                int step = (initPart == 20 || initPart == 21) ? 1 : std::max<int>(1, (c->maxVal - c->minVal) / 5);
                int dir  = (initPart == 20 || initPart == 22) ? -1 : 1;
                c->value = static_cast<int16_t>(std::clamp<int>(c->value + dir * step, c->minVal, c->maxVal));
                syncControlRecordToRam(*c);
                drawControl(*c);
            }
        }
        if (mouseBtnDown_) {
            ++ctrlTrack_.tickCount;
            cpu_.pc -= 4u;
            cpu_.yieldRequested = true;
            return;
        }
        ctrlTrack_ = ControlTrackState{};
        for (auto it = events_.begin(); it != events_.end(); ++it) {
            if (it->what == 2u) { events_.erase(it); break; }
        }
        retI16(curPart == initPart ? initPart : 0);
        return;
    }

    // Standard push button (10) / checkbox / radio (11)
    if (mouseBtnDown_) {
        uint8_t wantHilite = (curPart == initPart) ? static_cast<uint8_t>(initPart) : 0u;
        if (c->hilite != wantHilite) {
            c->hilite = wantHilite;
            syncControlRecordToRam(*c);
            drawControl(*c);
        }
        if (effAction && curPart == initPart && ctrlTrack_.tickCount == 0) {
            invokeAction(initPart);
        }
        ++ctrlTrack_.tickCount;
        cpu_.pc -= 4u;
        cpu_.yieldRequested = true;
        return;
    }

    // Immediate click-and-release: invoke actionProc if supplied and still inside
    bool inside = (curPart == initPart) || (ctrlTrack_.tickCount == 0 && hitTestControlPart(*c, startPt) == initPart);
    if (inside && effAction && ctrlTrack_.tickCount == 0) {
        invokeAction(initPart);
        c = findControlByHandle(ctlH);
    }
    if (c && c->hilite != 0u) {
        c->hilite = 0u;
        syncControlRecordToRam(*c);
        drawControl(*c);
    }
    ctrlTrack_ = ControlTrackState{};
    for (auto it = events_.begin(); it != events_.end(); ++it) {
        if (it->what == 2u) { events_.erase(it); break; }
    }
    retI16(inside ? initPart : 0);
}

bool PPCToolbox::isSystemFallbackHandle(uint32_t h) const {
    if (!h) return false;
    for (const auto& kv : sysResCache_) {
        if (kv.second == h) return true;
    }
    return h == sysOwnerNameHandle_;
}

uint32_t PPCToolbox::loadSystemFallbackResource(uint32_t type, int16_t id) {
    uint64_t key = (static_cast<uint64_t>(type) << 16) | static_cast<uint16_t>(id);
    if (auto it = sysResCache_.find(key); it != sysResCache_.end() && it->second != 0u) {
        sysResErrClear_ = true;
        return it->second;
    }

    std::vector<uint8_t> raw;
    if (type == fourCC("CURS")) {
        CursorType ct = CURSOR_ARROW;
        if (id == 1)      ct = CURSOR_IBEAM;
        else if (id == 2) ct = CURSOR_CROSS;
        else if (id == 3) ct = CURSOR_PLUS;
        else if (id == 4) ct = CURSOR_WATCH;
        else return 0u;
        const MacCursor& cur = QuickDraw::standardCursor(ct);
        raw.resize(68u, 0);
        for (int i = 0; i < 16; ++i) {
            raw[i * 2 + 0] = static_cast<uint8_t>(cur.data[i] >> 8);
            raw[i * 2 + 1] = static_cast<uint8_t>(cur.data[i] & 0xFF);
            raw[32 + i * 2 + 0] = static_cast<uint8_t>(cur.mask[i] >> 8);
            raw[32 + i * 2 + 1] = static_cast<uint8_t>(cur.mask[i] & 0xFF);
        }
        raw[64] = static_cast<uint8_t>(static_cast<uint16_t>(cur.hotV) >> 8);
        raw[65] = static_cast<uint8_t>(static_cast<uint16_t>(cur.hotV) & 0xFF);
        raw[66] = static_cast<uint8_t>(static_cast<uint16_t>(cur.hotH) >> 8);
        raw[67] = static_cast<uint8_t>(static_cast<uint16_t>(cur.hotH) & 0xFF);
    } else if (type == fourCC("PAT#") && id == 0) {
        // Authentic System 7.5.5 38 QuickDraw system patterns (1-based #1=Black, #4=Gray, #20=White)
        raw.reserve(2u + 38u * 8u);
        raw.push_back(0u);
        raw.push_back(38u);
        for (int i = 0; i < 38; ++i) {
            const Pattern& p = QuickDraw::pattern((i + 1) % 24);
            raw.insert(raw.end(), p.begin(), p.end());
        }
    } else if (type == fourCC("PAT ") && id >= 1 && id <= 38) {
        const Pattern& p = QuickDraw::pattern(id % 24);
        raw.assign(p.begin(), p.end());
    } else if (type == fourCC("ICON") && (id == 0 || id == 1 || id == 2)) {
        // Authentic 32x32 Classic Mac Alert Icons: 0=Stop (octagon/hand), 1=Note (speech), 2=Caution (triangle !)
        raw.assign(128u, 0);
        auto setPx = [&](int x, int y) {
            if (x >= 0 && x < 32 && y >= 0 && y < 32) {
                raw[static_cast<size_t>(y * 4 + (x >> 3))] |= static_cast<uint8_t>(0x80u >> (x & 7));
            }
        };
        if (id == 0) { // Stop octagon + palm bar
            for (int y = 2; y < 30; ++y) {
                int cut = (y < 10) ? (10 - y) : ((y > 21) ? (y - 21) : 0);
                for (int x = 2 + cut; x < 30 - cut; ++x) {
                    bool border = (y <= 3 || y >= 28 || x <= 3 + cut || x >= 28 - cut);
                    bool bar = (y >= 13 && y <= 18 && x >= 8 && x <= 23);
                    if (border || bar) setPx(x, y);
                }
            }
        } else if (id == 1) { // Note speech bubble with 'i'
            for (int y = 3; y < 25; ++y) {
                for (int x = 3; x < 29; ++x) {
                    bool border = (y <= 4 || y >= 23 || x <= 4 || x >= 27);
                    bool dot = (y >= 8 && y <= 10 && x >= 15 && x <= 17);
                    bool stem = (y >= 12 && y <= 20 && x >= 15 && x <= 17);
                    if (border || dot || stem) setPx(x, y);
                }
            }
            for (int k = 0; k < 5; ++k) { setPx(9 + k, 25 + k); setPx(14, 25 + k); }
        } else { // Caution triangle with '!'
            for (int y = 3; y < 29; ++y) {
                int half = ((y - 3) * 13) / 25;
                int xL = 15 - half, xR = 16 + half;
                for (int x = xL; x <= xR; ++x) {
                    bool border = (y >= 27 || x <= xL + 1 || x >= xR - 1);
                    bool stem = (y >= 10 && y <= 20 && x >= 15 && x <= 16);
                    bool dot  = (y >= 23 && y <= 25 && x >= 15 && x <= 16);
                    if (border || stem || dot) setPx(x, y);
                }
            }
        }
    } else if (type == fourCC("clut") && (id == 8 || id == 4 || id == 2 || id == 1 || id == 40 || id == 36 || id == 34)) {
        uint32_t ctH = cqd_.getCTable(id);
        if (ctH) {
            sysResCache_[key] = ctH;
            sysResErrClear_ = true;
            return ctH;
        }
        return 0u;
    } else if (type == fourCC("STR ") && id == -16096) {
        const std::string owner = "ClassicMac User";
        raw.push_back(static_cast<uint8_t>(owner.size()));
        raw.insert(raw.end(), owner.begin(), owner.end());
    } else if (type == fourCC("STR#") && id == -16395) {
        // System 7.5.5 Machine Name STR# (-16395)
        const char* names[4] = {"Macintosh", "Power Macintosh 8100/80", "Power Macintosh 6100/60", "Power Macintosh 7100/66"};
        raw.push_back(0u); raw.push_back(4u);
        for (const char* s : names) {
            size_t n = std::strlen(s);
            raw.push_back(static_cast<uint8_t>(n));
            raw.insert(raw.end(), s, s + n);
        }
    } else {
        return 0u;
    }

    uint32_t h = mem_.newHandle(static_cast<uint32_t>(raw.size()), true);
    if (!h) return 0u;
    mem_.writeBytes(mem_.derefHandle(h), raw.data(), static_cast<uint32_t>(raw.size()));
    sysResCache_[key] = h;
    sysResErrClear_ = true;
    return h;
}

void PPCToolbox::drawAppChrome() {
    qd_.clearTargetSurface();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    // Classic Macintosh 50% gray desktop background below menu bar
    uint16_t mbarH = mem_.read16(lm::MBarHeight);
    MacRect desk = {static_cast<int16_t>(mbarH), 0,
                    static_cast<int16_t>(mem_.screenHeight()),
                    static_cast<int16_t>(mem_.screenWidth())};
    qd_.setForeColor({0, 0, 0});
    qd_.setBackColor({255, 255, 255});
    bool filledDesk = false;
    if (deskCPatHandle_) {
        DecodedPixPat pp{};
        if (cqd_.decodePixPat(deskCPatHandle_, pp)) {
            cqd_.fillRectWithPixPat(desk, pp);
            filledDesk = true;
        }
    }
    if (!filledDesk) qd_.fillRect(desk, QuickDraw::PAT_GRAY);
    drawAppMenuBar();
    for (size_t i = 0; i < windows_.size(); ++i) {
        if (!windows_[i].visible) continue;
        bool active = (i + 1 == windows_.size());
        drawWindowChrome(windows_[i], active, true);
        windows_[i].frameDrawn = true;
        windows_[i].needsUpdate = true;
    }
    if (currentPort_) cqd_.syncQuickDrawFromPort(currentPort_);
}

void PPCToolbox::drawControl(const PPCControl& c) {
    if (!c.visible) return;
    uint32_t savedPort = currentPort_;
    if (c.windowPtr) cqd_.syncQuickDrawFromPort(c.windowPtr);
    if (isPopupMenuControl(c)) {
        drawPopupControl(c);
    } else if (isScrollbarControl(c)) {
        int range = std::max<int>(0, c.maxVal - c.minVal);
        int pos   = std::clamp<int>(c.value - c.minVal, 0, range);
        int page  = std::max<int>(1, range / 5);
        bool act  = c.active && (c.hilite != 255);
        if (c.rect.width() > c.rect.height()) {
            qd_.drawHScrollBar(c.rect, pos, range, page, act);
        } else {
            qd_.drawVScrollBar(c.rect, pos, range, page, act);
        }
    } else {
        int baseProc = c.procID & 0x0F;
        if (baseProc == 0) {
            qd_.drawButton(c.rect, c.title, false, c.hilite != 0 && c.hilite != 255);
        } else if (baseProc == 1 || baseProc == 2) {
            qd_.drawCheckbox(c.rect.left, c.rect.top, c.title, c.value != 0);
        } else {
            qd_.drawVScrollBar(c.rect, c.value, std::max<int>(1, c.maxVal - c.minVal), 10, c.active);
        }
    }
    if (savedPort) cqd_.syncQuickDrawFromPort(savedPort);
}

uint32_t PPCToolbox::createWindowInternal(uint32_t wStorage, const MacRect& bounds,
                                          const std::string& title, bool visible,
                                          int16_t procID, bool goAway, uint32_t refCon, bool isColor) {
    uint32_t ptr = wStorage ? wStorage : mem_.newPtr(156u, true);
    if (!ptr) return 0u;

    MacRect portRect = {0, 0, static_cast<int16_t>(bounds.bottom - bounds.top),
                              static_cast<int16_t>(bounds.right  - bounds.left)};
    MacRect localBounds = {static_cast<int16_t>(-bounds.top), static_cast<int16_t>(-bounds.left),
                           static_cast<int16_t>(mem_.screenHeight() - bounds.top),
                           static_cast<int16_t>(mem_.screenWidth()  - bounds.left)};
    if (isColor) {
        cqd_.initCGrafPort(ptr, localBounds, portRect, 0u);
    } else {
        cqd_.initCGrafPort(ptr, localBounds, portRect, 0u); // Safe unified backing
    }

    // WindowRecord fields (+108..+155)
    mem_.write16(ptr + 108u, 8u); // windowKind = userKind
    mem_.write8 (ptr + 110u, visible ? 1u : 0u);
    mem_.write8 (ptr + 111u, 1u); // hilited
    mem_.write8 (ptr + 112u, goAway ? 1u : 0u);
    int bp = procID & 0x0F;
    int16_t titleBarH = (procID < 16 && (bp == 1 || bp == 2 || bp == 3)) ? 0 : 19;
    MacRect strucRect = {
        static_cast<int16_t>(bounds.top - titleBarH),
        static_cast<int16_t>(bounds.left - 1),
        static_cast<int16_t>(bounds.bottom + 1),
        static_cast<int16_t>(bounds.right + 1)
    };
    mem_.write32(ptr + 114u, createRectRegion(strucRect)); // strucRgn
    mem_.write32(ptr + 118u, createRectRegion(bounds));    // contRgn
    mem_.write32(ptr + 122u, createRectRegion(bounds));    // updateRgn
    // WStateData handle at +130 (dataHandle): userState(8) + stdState(8)
    uint32_t wStateH = mem_.newHandle(16u, true);
    if (wStateH) {
        uint32_t ws = mem_.derefHandle(wStateH);
        uint16_t mbarH = mem_.read16(lm::MBarHeight);
        if (mbarH == 0u) mbarH = 20u;
        int16_t stdTop = static_cast<int16_t>(mbarH + titleBarH + 3);
        mem_.writeRect(ws + 0u, bounds);
        mem_.writeRect(ws + 8u, {stdTop, 4, static_cast<int16_t>(mem_.screenHeight() - 4),
                                 static_cast<int16_t>(mem_.screenWidth() - 4)});
    }
    mem_.write32(ptr + 130u, wStateH);
    uint32_t titleH = mem_.newHandle(static_cast<uint32_t>(title.size() + 2u), true);
    if (titleH) mem_.writePString(mem_.derefHandle(titleH), title);
    mem_.write32(ptr + 134u, titleH);
    mem_.write32(ptr + 148u, refCon);

    PPCWindow w;
    w.ptr = ptr;
    w.contentRect = bounds;
    w.title = title;
    w.visible = visible;
    w.hilited = true;
    w.hasGoAway = goAway;
    w.procID = procID;
    w.refCon = refCon;
    w.needsUpdate = visible;
    w.isColorPort = isColor;
    // Deactivate previous front visible window chrome before activating new front window
    if (visible) {
        for (auto it = windows_.rbegin(); it != windows_.rend(); ++it) {
            if (it->visible && it->hilited) {
                it->hilited = false;
                mem_.write8(it->ptr + 111u, 0u);
                drawWindowChrome(*it, false, false);
                break;
            }
        }
    }
    windows_.push_back(w);
    mem_.write32(lm::WindowList, windows_.back().ptr);

    if (visible) {
        drawWindowChrome(windows_.back(), true, true);
        windows_.back().frameDrawn = true;
    }
    return ptr;
}

void PPCToolbox::parseDitlItems(PPCDialog& dlg, const uint8_t* data, size_t len) {
    dlg.items.clear();
    parseDitlItemsAppend(dlg, data, len, 0, 0, nullptr);
}

void PPCToolbox::parseDitlItemsAppend(PPCDialog& dlg, const uint8_t* data, size_t len,
                                      int16_t dx, int16_t dy, MacRect* outAddedBounds) {
    if (!data || len < 2u) return;
    int count = ((static_cast<int>(data[0]) << 8) | data[1]) + 1;
    size_t pos = 2u;
    bool haveBounds = false;
    MacRect added{0, 0, 0, 0};
    for (int i = 0; i < count && pos + 14u <= len; ++i) {
        PPCDialogItem item;
        pos += 4u; // placeholder handle
        item.box.top    = static_cast<int16_t>(((data[pos] << 8) | data[pos + 1]) + dy);
        item.box.left   = static_cast<int16_t>(((data[pos + 2] << 8) | data[pos + 3]) + dx);
        item.box.bottom = static_cast<int16_t>(((data[pos + 4] << 8) | data[pos + 5]) + dy);
        item.box.right  = static_cast<int16_t>(((data[pos + 6] << 8) | data[pos + 7]) + dx);
        pos += 8u;
        if (!haveBounds) {
            added = item.box;
            haveBounds = true;
        } else {
            added.top    = std::min(added.top, item.box.top);
            added.left   = std::min(added.left, item.box.left);
            added.bottom = std::max(added.bottom, item.box.bottom);
            added.right  = std::max(added.right, item.box.right);
        }
        item.itemType = data[pos++];
        uint8_t dataLen = data[pos++];
        if (pos + dataLen > len) dataLen = static_cast<uint8_t>(len - pos);
        int baseType = item.itemType & 0x7F;
        if (baseType == 4 || baseType == 5 || baseType == 6) {
            item.text.assign(reinterpret_cast<const char*>(data + pos), dataLen);
            PPCControl c;
            c.handle    = mem_.newHandle(48u, true);
            c.windowPtr = dlg.ptr;
            c.rect      = item.box;
            c.title     = item.text;
            c.visible   = true;
            c.value     = 0;
            c.minVal    = 0;
            c.maxVal    = 1;
            c.procID    = static_cast<int16_t>(baseType == 4 ? 0 : (baseType == 5 ? 1 : 2));
            item.handle = c.handle;
            controls_.push_back(std::move(c));
        } else if (baseType == 7 && dataLen >= 2u) {
            int16_t cntlID = static_cast<int16_t>((data[pos] << 8) | data[pos + 1]);
            PPCControl c;
            c.handle    = mem_.newHandle(48u, true);
            c.windowPtr = dlg.ptr;
            c.rect      = item.box;
            c.visible   = true;
            c.minVal    = 0;
            c.maxVal    = 1;
            if (auto* rf = vfs_.appResourceFork()) {
                if (const auto* ce = rf->find(fourCC("CNTL"), cntlID); ce && ce->data.size() >= 22u) {
                    const uint8_t* cd = ce->data.data();
                    c.value  = static_cast<int16_t>((cd[8] << 8) | cd[9]);
                    c.minVal = static_cast<int16_t>((cd[12] << 8) | cd[13]);
                    c.maxVal = static_cast<int16_t>((cd[14] << 8) | cd[15]);
                    c.procID = static_cast<int16_t>((cd[16] << 8) | cd[17]);
                    uint8_t tl = cd[22];
                    if (23u + tl <= ce->data.size()) c.title.assign(reinterpret_cast<const char*>(cd + 23), tl);
                }
            }
            item.text   = c.title;
            item.handle = c.handle;
            controls_.push_back(std::move(c));
        } else if (baseType == 8 || baseType == 16) {
            item.text.assign(reinterpret_cast<const char*>(data + pos), dataLen);
            uint32_t th = mem_.newHandle(std::max<uint32_t>(static_cast<uint32_t>(item.text.size()), 1u), true);
            if (th && !item.text.empty()) {
                mem_.writeBytes(mem_.derefHandle(th), item.text.data(), static_cast<uint32_t>(item.text.size()));
            }
            item.handle = th;
        } else if (baseType == 64 && dataLen >= 2u) {
            int16_t pictID = static_cast<int16_t>((data[pos] << 8) | data[pos + 1]);
            item.handle = vfs_.loadResourceHandle(mem_, fourCC("PICT"), pictID, false, true);
        }
        pos += dataLen;
        if (dataLen & 1u) ++pos;
        dlg.items.push_back(std::move(item));
    }
    if (outAddedBounds && haveBounds) *outAddedBounds = added;
}

void PPCToolbox::insertMenuItemsSpec(PPCMenu& m, const std::string& spec, int16_t afterItem) {
    size_t pos = (afterItem <= 0) ? 0u : std::min<size_t>(static_cast<size_t>(afterItem), m.items.size());
    size_t i = 0;
    while (i < spec.size()) {
        size_t sep = spec.find_first_of(";\r", i);
        std::string raw = (sep == std::string::npos) ? spec.substr(i) : spec.substr(i, sep - i);
        i = (sep == std::string::npos) ? spec.size() : sep + 1u;
        if (raw.empty()) continue;
        PPCMenuItem it;
        std::string label;
        for (size_t k = 0; k < raw.size(); ++k) {
            char ch = raw[k];
            if (ch == '/' && k + 1u < raw.size()) {
                it.cmdKey = raw[++k];
            } else if (ch == '!' && k + 1u < raw.size()) {
                it.markChar = static_cast<uint8_t>(raw[++k]);
                it.checked = (it.markChar != 0u);
            } else if (ch == '(') {
                it.enabled = false;
            } else if (ch == '<' && k + 1u < raw.size()) {
                char sc = raw[++k];
                if (sc == 'B') it.style |= 0x01u;
                else if (sc == 'I') it.style |= 0x02u;
                else if (sc == 'U') it.style |= 0x04u;
                else if (sc == 'O') it.style |= 0x08u;
                else if (sc == 'S') it.style |= 0x10u;
            } else if (ch == '^' && k + 1u < raw.size()) {
                char ic = raw[++k];
                if (ic >= '1' && ic <= '9') it.icon = static_cast<uint8_t>(ic - '0');
            } else {
                label.push_back(ch);
            }
        }
        it.text = label;
        it.isSeparator = (!it.text.empty() && it.text[0] == '-');
        if (it.isSeparator) it.enabled = false;
        m.items.insert(m.items.begin() + static_cast<ptrdiff_t>(pos++), std::move(it));
    }
}

void PPCToolbox::appendResMenuItems(PPCMenu& m, uint32_t resType, int16_t afterItem) {
    int16_t cnt = vfs_.countResources(resType, false);
    if (cnt <= 0) return;
    std::vector<std::string> names;
    names.reserve(static_cast<size_t>(cnt));
    for (int16_t i = 1; i <= cnt; ++i) {
        uint32_t h = vfs_.getIndResourceHandle(mem_, resType, i, false, false);
        if (!h) continue;
        int16_t id = 0; uint32_t t = 0; std::string nm;
        if (vfs_.getResInfo(h, id, t, nm, &mem_) && !nm.empty() && nm[0] != '.' && nm[0] != '%') {
            names.push_back(nm);
        }
    }
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    size_t pos = (afterItem <= 0) ? 0u : std::min<size_t>(static_cast<size_t>(afterItem), m.items.size());
    for (const auto& nm : names) {
        PPCMenuItem it;
        it.text = nm;
        m.items.insert(m.items.begin() + static_cast<ptrdiff_t>(pos++), std::move(it));
    }
}

void PPCToolbox::invalWindowRect(PPCWindow& w, const MacRect& localR) {
    uint32_t ur = mem_.read32(w.ptr + 122u);
    if (!ur) {
        ur = createRectRegion({0, 0, 0, 0});
        mem_.write32(w.ptr + 122u, ur);
    }
    MacRect pr = mem_.readRect(w.ptr + 16u);
    int16_t dx = static_cast<int16_t>(w.contentRect.left - pr.left);
    int16_t dy = static_cast<int16_t>(w.contentRect.top - pr.top);
    MacRect g{
        static_cast<int16_t>(std::max<int>(w.contentRect.top, localR.top + dy)),
        static_cast<int16_t>(std::max<int>(w.contentRect.left, localR.left + dx)),
        static_cast<int16_t>(std::min<int>(w.contentRect.bottom, localR.bottom + dy)),
        static_cast<int16_t>(std::min<int>(w.contentRect.right, localR.right + dx))
    };
    if (!g.empty()) {
        uint32_t tmp = createRectRegion(g);
        cqd_.unionRgn(ur, tmp, ur);
        mem_.disposeHandle(tmp);
    }
    w.needsUpdate = !cqd_.emptyRgn(ur);
}

void PPCToolbox::validWindowRect(PPCWindow& w, const MacRect& localR) {
    uint32_t ur = mem_.read32(w.ptr + 122u);
    if (!ur) { w.needsUpdate = false; return; }
    MacRect pr = mem_.readRect(w.ptr + 16u);
    int16_t dx = static_cast<int16_t>(w.contentRect.left - pr.left);
    int16_t dy = static_cast<int16_t>(w.contentRect.top - pr.top);
    MacRect g{
        static_cast<int16_t>(localR.top + dy),
        static_cast<int16_t>(localR.left + dx),
        static_cast<int16_t>(localR.bottom + dy),
        static_cast<int16_t>(localR.right + dx)
    };
    if (!g.empty()) {
        uint32_t tmp = createRectRegion(g);
        cqd_.diffRgn(ur, tmp, ur);
        mem_.disposeHandle(tmp);
    }
    w.needsUpdate = !cqd_.emptyRgn(ur);
}

void PPCToolbox::invalWindowRgn(PPCWindow& w, uint32_t rgnH) {
    if (!rgnH) return;
    uint32_t ur = mem_.read32(w.ptr + 122u);
    if (!ur) {
        ur = createRectRegion({0, 0, 0, 0});
        mem_.write32(w.ptr + 122u, ur);
    }
    uint32_t tmp = createRectRegion({0, 0, 0, 0});
    cqd_.copyRgn(rgnH, tmp);
    MacRect pr = mem_.readRect(w.ptr + 16u);
    cqd_.offsetRgn(tmp,
                   static_cast<int16_t>(w.contentRect.left - pr.left),
                   static_cast<int16_t>(w.contentRect.top - pr.top));
    uint32_t cont = createRectRegion(w.contentRect);
    cqd_.sectRgn(tmp, cont, tmp);
    cqd_.unionRgn(ur, tmp, ur);
    mem_.disposeHandle(cont);
    mem_.disposeHandle(tmp);
    w.needsUpdate = !cqd_.emptyRgn(ur);
}

void PPCToolbox::validWindowRgn(PPCWindow& w, uint32_t rgnH) {
    if (!rgnH) return;
    uint32_t ur = mem_.read32(w.ptr + 122u);
    if (!ur) { w.needsUpdate = false; return; }
    uint32_t tmp = createRectRegion({0, 0, 0, 0});
    cqd_.copyRgn(rgnH, tmp);
    MacRect pr = mem_.readRect(w.ptr + 16u);
    cqd_.offsetRgn(tmp,
                   static_cast<int16_t>(w.contentRect.left - pr.left),
                   static_cast<int16_t>(w.contentRect.top - pr.top));
    cqd_.diffRgn(ur, tmp, ur);
    mem_.disposeHandle(tmp);
    w.needsUpdate = !cqd_.emptyRgn(ur);
}

uint32_t PPCToolbox::ensureDefaultWinColorTable() {
    auto it = winColorTables_.find(0u);
    if (it != winColorTables_.end() && it->second != 0u) return it->second;
    // Standard 5-entry WinCTab: content, frame, text, hilite, titleBar
    uint32_t h = mem_.newHandle(8u + 5u * 8u, true);
    if (!h) return 0u;
    uint32_t p = mem_.derefHandle(h);
    mem_.write32(p + 0u, 1u); // wCSeed
    mem_.write16(p + 4u, 0u); // wCReserved
    mem_.write16(p + 6u, 4u); // ctSize (5 entries - 1)
    auto putSpec = [&](int idx, uint16_t r, uint16_t g, uint16_t b) {
        uint32_t e = p + 8u + static_cast<uint32_t>(idx * 8);
        mem_.write16(e + 0u, static_cast<uint16_t>(idx));
        mem_.write16(e + 2u, r);
        mem_.write16(e + 4u, g);
        mem_.write16(e + 6u, b);
    };
    putSpec(0, 0xFFFFu, 0xFFFFu, 0xFFFFu); // wContentColor
    putSpec(1, 0x0000u, 0x0000u, 0x0000u); // wFrameColor
    putSpec(2, 0x0000u, 0x0000u, 0x0000u); // wTextColor
    putSpec(3, 0x0000u, 0x0000u, 0x0000u); // wHiliteColor
    putSpec(4, 0xFFFFu, 0xFFFFu, 0xFFFFu); // wTitleBarColor
    winColorTables_[0u] = h;
    return h;
}

uint32_t PPCToolbox::ensureAuxWinHandle(uint32_t winPtr, uint32_t ctabH) {
    uint32_t h = 0u;
    auto it = auxWinHandles_.find(winPtr);
    if (it != auxWinHandles_.end() && it->second != 0u && mem_.derefHandle(it->second) != 0u) {
        h = it->second;
    } else {
        h = mem_.newHandle(28u, true);
        if (!h) return 0u;
        auxWinHandles_[winPtr] = h;
    }
    uint32_t p = mem_.derefHandle(h);
    mem_.write32(p + 0u, 0u);     // awNext
    mem_.write32(p + 4u, winPtr); // awOwner
    mem_.write32(p + 8u, ctabH);  // awCTable
    return h;
}

bool PPCToolbox::runStdDialogFilter(uint32_t dlgPtr, uint32_t evtPtr, uint32_t itemHitPtr) {
    if (!evtPtr) return false;
    PPCDialog* d = findDialog(dlgPtr);
    uint16_t what = mem_.read16(evtPtr + 0u);
    uint32_t msg  = mem_.read32(evtPtr + 2u);
    uint16_t mods = mem_.read16(evtPtr + 14u);
    if (what == 3u || what == 5u) { // keyDown / autoKey
        uint8_t ch = static_cast<uint8_t>(msg & 0xFFu);
        if ((ch == 0x0Du || ch == 0x03u) && d && d->defaultItem > 0) {
            if (itemHitPtr) mem_.write16(itemHitPtr, static_cast<uint16_t>(d->defaultItem));
            return true;
        }
        if ((ch == 0x1Bu || (ch == '.' && (mods & 0x0100u) != 0u)) && d && d->cancelItem > 0) {
            if (itemHitPtr) mem_.write16(itemHitPtr, static_cast<uint16_t>(d->cancelItem));
            return true;
        }
    } else if (what == 1u && d) { // mouseDown
        MacPoint pt = mem_.readPoint(evtPtr + 10u);
        int16_t lx = static_cast<int16_t>(pt.h - d->bounds.left);
        int16_t ly = static_cast<int16_t>(pt.v - d->bounds.top);
        for (size_t i = 0; i < d->items.size(); ++i) {
            const auto& it = d->items[i];
            if (it.hidden || (it.itemType & 0x80) != 0) continue;
            if (it.box.contains(lx, ly)) {
                if (itemHitPtr) mem_.write16(itemHitPtr, static_cast<uint16_t>(i + 1));
                return true;
            }
        }
    }
    return false;
}

void PPCToolbox::drawDialog(uint32_t dlgPtr) {
    PPCDialog* dlg = findDialog(dlgPtr);
    if (!dlg) return;
    uint32_t savedPort = currentPort_;
    currentPort_ = dlgPtr;
    cqd_.syncQuickDrawFromPort(dlgPtr);
    for (size_t i = 0; i < dlg->items.size(); ++i) {
        const auto& it = dlg->items[i];
        if (it.hidden) continue;
        int baseType = it.itemType & 0x7F;
        if (baseType == 4) {
            bool isDef = (dlg->defaultItem > 0) ? (static_cast<int16_t>(i + 1) == dlg->defaultItem) : (i == 0);
            qd_.drawButton(it.box, it.text, isDef, false);
        } else if (baseType == 5 || baseType == 6) {
            bool checked = false;
            for (const auto& c : controls_) {
                if (c.handle == it.handle) { checked = (c.value != 0); break; }
            }
            qd_.drawCheckbox(it.box.left, it.box.top, it.text, checked);
        } else if (baseType == 8 || baseType == 16) {
            qd_.drawStringAt(it.box.left, static_cast<int16_t>(it.box.top + 12), it.text);
        } else if (baseType == 64 && it.handle) {
            PictDecoder::drawPicture(mem_, qd_, cqd_, dlgPtr, it.handle, it.box);
        } else if (baseType == 0 && it.handle) {
            // UserItem UPP callback: void myUserItem(DialogPtr dlg, short itemNo)
            uint32_t tvec = resolveUPPToTVector(it.handle);
            if (tvec) {
                uint32_t cbArgs[2] = {dlgPtr, static_cast<uint32_t>(i + 1)};
                cpu_.callTVector(tvec, cbArgs, 2u);
            }
        }
    }
    currentPort_ = savedPort;
    if (savedPort) cqd_.syncQuickDrawFromPort(savedPort);
}

uint32_t PPCToolbox::createDialogInternal(uint32_t dStorage, const MacRect& bounds,
                                          const std::string& title, bool visible,
                                          int16_t procID, bool goAway, uint32_t refCon,
                                          uint32_t itemsHandle, const std::vector<uint8_t>* rawDitl) {
    uint32_t ptr = dStorage ? dStorage : mem_.newPtr(170u, true);
    if (!ptr) return 0u;
    createWindowInternal(ptr, bounds, title, visible, procID, goAway, refCon, true);
    PPCDialog dlg;
    dlg.ptr = ptr;
    dlg.bounds = bounds;
    dlg.procID = procID;
    dlg.title = title;
    dlg.visible = visible;
    dlg.itemsHandle = itemsHandle;
    if (rawDitl) {
        parseDitlItems(dlg, rawDitl->data(), rawDitl->size());
    } else if (itemsHandle) {
        uint32_t sz = mem_.getHandleSize(itemsHandle);
        uint32_t p  = mem_.derefHandle(itemsHandle);
        if (p && sz > 0u) {
            std::vector<uint8_t> tmp(sz);
            mem_.readBytes(p, tmp.data(), sz);
            parseDitlItems(dlg, tmp.data(), tmp.size());
        }
    }
    dialogs_.push_back(std::move(dlg));
    if (visible) drawDialog(ptr);
    return ptr;
}

bool PPCToolbox::nextEventInternal(uint16_t mask, uint32_t evtPtr, bool removeFromQueue) {
    auto writeEvent = [&](const PPCEvent& e) {
        if (!evtPtr) return;
        mem_.write16(evtPtr + 0u,  e.what);
        mem_.write32(evtPtr + 2u,  e.message);
        mem_.write32(evtPtr + 6u,  e.when);
        mem_.writePoint(evtPtr + 10u, e.where);
        mem_.write16(evtPtr + 14u, e.modifiers);
    };

    for (auto it = events_.begin(); it != events_.end(); ++it) {
        bool matches = (it->what == 23u) ? ((mask & 0x0400u) != 0u) // kHighLevelEventMask = 0x0400 (osMask/highLevelEventMask)
                                         : ((mask & (1u << it->what)) != 0u);
        if (matches) {
            PPCEvent ev = *it;
            if (ev.evQElPtr != 0u) {
                ev.what      = mem_.read16(ev.evQElPtr + 6u);
                ev.message   = mem_.read32(ev.evQElPtr + 8u);
                ev.when      = mem_.read32(ev.evQElPtr + 12u);
                ev.where     = mem_.readPoint(ev.evQElPtr + 16u);
                ev.modifiers = mem_.read16(ev.evQElPtr + 20u);
            }
            if (removeFromQueue) {
                if (ev.evQElPtr != 0u) mem_.disposePtr(ev.evQElPtr);
                events_.erase(it);
            }
            writeEvent(ev);
            consecutiveNullEvents_ = 0;
            return true;
        }
    }

    // Deliver pending update event for any window needing redraw
    if (mask & (1u << 6)) {
        for (auto& w : windows_) {
            if (w.visible && w.needsUpdate) {
                PPCEvent ev;
                ev.what = 6; // updateEvt
                ev.message = w.ptr;
                ev.when = ticks_;
                ev.where = mousePos_;
                ev.modifiers = curModifiers_;
                if (removeFromQueue) w.needsUpdate = false;
                writeEvent(ev);
                consecutiveNullEvents_ = 0;
                return true;
            }
        }
    }

    PPCEvent nullEv;
    nullEv.what = 0;
    nullEv.when = ticks_;
    nullEv.where = mousePos_;
    nullEv.modifiers = curModifiers_;
    writeEvent(nullEv);
    return false;
}

// =========================================================================
// Printf / Scanf PowerPC CFM Varargs Engine
// =========================================================================
int PPCToolbox::formatPrintf(char* outBuf, size_t outCap, const std::string& fmt,
                             uint32_t firstArgSlot, uint32_t vaListAddr, bool useVaList) {
    uint32_t slot = firstArgSlot;
    uint32_t fpSlot = 0;
    uint32_t vaCur = vaListAddr;

    auto nextU32 = [&]() -> uint32_t {
        if (useVaList) {
            uint32_t v = mem_.read32(vaCur);
            vaCur += 4u;
            return v;
        }
        return argU32(slot++);
    };
    auto nextF64 = [&]() -> double {
        if (useVaList) {
            uint64_t hi = mem_.read32(vaCur);
            uint64_t lo = mem_.read32(vaCur + 4u);
            vaCur += 8u;
            uint64_t bits = (hi << 32) | lo;
            double d;
            std::memcpy(&d, &bits, 8);
            return d;
        }
        double d;
        if (fpSlot < 13u) {
            d = cpu_.fpr[1u + fpSlot++];
            slot += 2u;
        } else {
            uint64_t hi = argU32(slot++);
            uint64_t lo = argU32(slot++);
            uint64_t bits = (hi << 32) | lo;
            std::memcpy(&d, &bits, 8);
        }
        return d;
    };

    std::string res;
    res.reserve(fmt.size() + 64u);

    for (size_t i = 0; i < fmt.size(); ) {
        if (fmt[i] != '%') {
            res.push_back(fmt[i++]);
            continue;
        }
        if (i + 1 < fmt.size() && fmt[i + 1] == '%') {
            res.push_back('%');
            i += 2;
            continue;
        }
        size_t specStart = i++;
        std::string spec = "%";
        while (i < fmt.size() && std::strchr("-+ #0", fmt[i])) spec.push_back(fmt[i++]);
        if (i < fmt.size() && fmt[i] == '*') {
            spec += std::to_string(static_cast<int32_t>(nextU32()));
            ++i;
        } else {
            while (i < fmt.size() && std::isdigit(static_cast<unsigned char>(fmt[i]))) spec.push_back(fmt[i++]);
        }
        if (i < fmt.size() && fmt[i] == '.') {
            spec.push_back('.');
            ++i;
            if (i < fmt.size() && fmt[i] == '*') {
                spec += std::to_string(static_cast<int32_t>(nextU32()));
                ++i;
            } else {
                while (i < fmt.size() && std::isdigit(static_cast<unsigned char>(fmt[i]))) spec.push_back(fmt[i++]);
            }
        }
        bool isLongLong = false;
        while (i < fmt.size() && (fmt[i] == 'h' || fmt[i] == 'l' || fmt[i] == 'L' || fmt[i] == 'z')) {
            if (fmt[i] == 'l' && i + 1 < fmt.size() && fmt[i + 1] == 'l') {
                isLongLong = true;
                i += 2;
            } else {
                ++i;
            }
        }
        if (i >= fmt.size()) {
            res.append(fmt, specStart, std::string::npos);
            break;
        }
        char conv = fmt[i++];
        char tmp[512];
        switch (conv) {
            case 'd': case 'i': {
                if (isLongLong) {
                    uint64_t hi = nextU32(); uint64_t lo = nextU32();
                    spec += "lld";
                    std::snprintf(tmp, sizeof(tmp), spec.c_str(), static_cast<long long>((hi << 32) | lo));
                } else {
                    spec.push_back(conv);
                    std::snprintf(tmp, sizeof(tmp), spec.c_str(), static_cast<int32_t>(nextU32()));
                }
                res += tmp;
                break;
            }
            case 'u': case 'x': case 'X': case 'o': {
                if (isLongLong) {
                    uint64_t hi = nextU32(); uint64_t lo = nextU32();
                    spec += "ll"; spec.push_back(conv);
                    std::snprintf(tmp, sizeof(tmp), spec.c_str(), static_cast<unsigned long long>((hi << 32) | lo));
                } else {
                    spec.push_back(conv);
                    std::snprintf(tmp, sizeof(tmp), spec.c_str(), nextU32());
                }
                res += tmp;
                break;
            }
            case 'p': {
                std::snprintf(tmp, sizeof(tmp), "0x%08X", nextU32());
                res += tmp;
                break;
            }
            case 'c': {
                spec.push_back('c');
                std::snprintf(tmp, sizeof(tmp), spec.c_str(), static_cast<int>(nextU32() & 0xFFu));
                res += tmp;
                break;
            }
            case 's': {
                uint32_t sAddr = nextU32();
                std::string s = sAddr ? readCString(sAddr) : "(null)";
                spec.push_back('s');
                std::vector<char> dyn(s.size() + 128u);
                std::snprintf(dyn.data(), dyn.size(), spec.c_str(), s.c_str());
                res += dyn.data();
                break;
            }
            case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': {
                double d = nextF64();
                spec.push_back(conv);
                std::snprintf(tmp, sizeof(tmp), spec.c_str(), d);
                res += tmp;
                break;
            }
            case 'n': {
                uint32_t p = nextU32();
                if (p) mem_.write32(p, static_cast<uint32_t>(res.size()));
                break;
            }
            default:
                res.push_back('%');
                res.push_back(conv);
                break;
        }
    }

    if (outBuf && outCap > 0u) {
        size_t copyLen = std::min(res.size(), outCap - 1u);
        std::memcpy(outBuf, res.data(), copyLen);
        outBuf[copyLen] = '\0';
    }
    return static_cast<int>(res.size());
}

int PPCToolbox::parseSscanf(const std::string& input, const std::string& fmt, uint32_t firstArgSlot) {
    size_t ip = 0;
    uint32_t slot = firstArgSlot;
    int matched = 0;

    auto skipWS = [&]() {
        while (ip < input.size() && std::isspace(static_cast<unsigned char>(input[ip]))) ++ip;
    };

    for (size_t fp = 0; fp < fmt.size(); ) {
        if (std::isspace(static_cast<unsigned char>(fmt[fp]))) {
            skipWS();
            ++fp;
            continue;
        }
        if (fmt[fp] != '%') {
            if (ip >= input.size() || input[ip] != fmt[fp]) break;
            ++ip; ++fp;
            continue;
        }
        ++fp;
        if (fp < fmt.size() && fmt[fp] == '%') {
            if (ip >= input.size() || input[ip] != '%') break;
            ++ip; ++fp;
            continue;
        }
        bool suppress = false;
        if (fp < fmt.size() && fmt[fp] == '*') { suppress = true; ++fp; }
        int width = 0;
        while (fp < fmt.size() && std::isdigit(static_cast<unsigned char>(fmt[fp]))) {
            width = width * 10 + (fmt[fp++] - '0');
        }
        bool isShort = false, isLong = false;
        if (fp < fmt.size() && fmt[fp] == 'h') { isShort = true; ++fp; }
        else if (fp < fmt.size() && fmt[fp] == 'l') { isLong = true; ++fp; }
        if (fp >= fmt.size()) break;
        char conv = fmt[fp++];

        if (conv != 'c') skipWS();
        if (ip >= input.size()) break;

        if (conv == 'd' || conv == 'i' || conv == 'u' || conv == 'x' || conv == 'X' || conv == 'o') {
            int base = (conv == 'x' || conv == 'X') ? 16 : (conv == 'o' ? 8 : (conv == 'i' ? 0 : 10));
            const char* start = input.c_str() + ip;
            char* endp = nullptr;
            long val = std::strtol(start, &endp, base);
            if (endp == start) break;
            ip = static_cast<size_t>(endp - input.c_str());
            if (!suppress) {
                uint32_t ptr = argU32(slot++);
                if (ptr) {
                    if (isShort) mem_.write16(ptr, static_cast<uint16_t>(val));
                    else         mem_.write32(ptr, static_cast<uint32_t>(val));
                }
                ++matched;
            }
        } else if (conv == 'f' || conv == 'e' || conv == 'g') {
            const char* start = input.c_str() + ip;
            char* endp = nullptr;
            double val = std::strtod(start, &endp);
            if (endp == start) break;
            ip = static_cast<size_t>(endp - input.c_str());
            if (!suppress) {
                uint32_t ptr = argU32(slot++);
                if (ptr) {
                    if (isLong) {
                        uint64_t b; std::memcpy(&b, &val, 8);
                        mem_.write32(ptr, static_cast<uint32_t>(b >> 32));
                        mem_.write32(ptr + 4u, static_cast<uint32_t>(b & 0xFFFFFFFFu));
                    } else {
                        float fv = static_cast<float>(val);
                        uint32_t b; std::memcpy(&b, &fv, 4);
                        mem_.write32(ptr, b);
                    }
                }
                ++matched;
            }
        } else if (conv == 's') {
            std::string tok;
            while (ip < input.size() && !std::isspace(static_cast<unsigned char>(input[ip])) &&
                   (width == 0 || static_cast<int>(tok.size()) < width)) {
                tok.push_back(input[ip++]);
            }
            if (tok.empty()) break;
            if (!suppress) {
                uint32_t ptr = argU32(slot++);
                if (ptr) writeCString(ptr, tok);
                ++matched;
            }
        } else if (conv == 'c') {
            int n = width > 0 ? width : 1;
            uint32_t ptr = suppress ? 0u : argU32(slot++);
            for (int k = 0; k < n && ip < input.size(); ++k) {
                uint8_t ch = static_cast<uint8_t>(input[ip++]);
                if (ptr) mem_.write8(ptr + static_cast<uint32_t>(k), ch);
            }
            if (!suppress) ++matched;
        }
    }
    return matched;
}

uint32_t PPCToolbox::allocStdioFile(StdioFile&& f) {
    uint32_t ptr = mem_.newPtr(32u, true);
    if (!ptr) return 0u;
    f.ptr = ptr;
    stdioFiles_[ptr] = std::move(f);
    return ptr;
}

PPCToolbox::StdioFile* PPCToolbox::findStdioFile(uint32_t ptr) {
    auto it = stdioFiles_.find(ptr);
    return (it != stdioFiles_.end()) ? &it->second : nullptr;
}

// =========================================================================
// Data Export & Symbol Lookup
// =========================================================================
uint32_t PPCToolbox::lookupDataExport(const std::string& /*lib*/, const std::string& sym) {
    if (sym == "qd") return qdGlobalsAddr_;
    if (sym == "errno" || sym == "_errno") return errnoAddr_;
    if (sym == "_iob" || sym == "__sF" || sym == "__files") return stdFilesAddr_;
    if (sym == "stdin")  return stdFilesAddr_;
    if (sym == "stdout") return stdFilesAddr_ + 64u;
    if (sym == "stderr") return stdFilesAddr_ + 128u;
    if (sym == "pi")       return piConstAddr_;
    if (sym == "NAN")      return nanConstAddr_;
    if (sym == "INFINITY") return infConstAddr_;
    return 0u;
}

PPCToolbox::HandlerFn PPCToolbox::lookupHandler(const std::string& /*lib*/, const std::string& sym) const {
    auto it = handlerTable_.find(sym);
    if (it != handlerTable_.end()) return it->second;

    // Strip leading "Mac" Carbon/Universal Headers 3.3+ prefix (e.g. MacSetPort -> SetPort)
    if (sym.size() > 3u && sym.compare(0, 3, "Mac") == 0) {
        it = handlerTable_.find(sym.substr(3));
        if (it != handlerTable_.end()) return it->second;
    }
    // Strip leading underscore for C/POSIX aliases (e.g. _strlen, _memcpy)
    if (sym.size() > 1u && sym[0] == '_') {
        it = handlerTable_.find(sym.substr(1));
        if (it != handlerTable_.end()) return it->second;
    }
    return nullptr;
}

void PPCToolbox::initHandlerTable() {
    handlerTable_.clear();
    registerInterfaceLibHandlers();
    registerStdCLibHandlers();
    registerMathLibHandlers();
    registerFixMathHandlers();
    registerMixedModeHandlers();
}

// =========================================================================
// 1. InterfaceLib / Toolbox / ColorQD / Events / Windows / Menus / Dialogs /
//    Controls / Resources / Files / Sound / DrawSprocket / CFM
// =========================================================================
void PPCToolbox::registerInterfaceLibHandlers() {
    auto reg = [&](const char* name, HandlerFn fn) { handlerTable_[name] = fn; };

    // ---- Memory Manager ----
    reg("NewPtr",          [](PPCToolbox& tb) { tb.retU32(tb.mem_.newPtr(tb.argU32(0), false)); });
    reg("NewPtrSys",       [](PPCToolbox& tb) { tb.retU32(tb.mem_.newPtr(tb.argU32(0), false)); });
    reg("NewPtrClear",     [](PPCToolbox& tb) { tb.retU32(tb.mem_.newPtr(tb.argU32(0), true)); });
    reg("NewPtrSysClear",  [](PPCToolbox& tb) { tb.retU32(tb.mem_.newPtr(tb.argU32(0), true)); });
    reg("DisposePtr",      [](PPCToolbox& tb) { tb.mem_.disposePtr(tb.argU32(0)); });
    reg("DisposPtr",       [](PPCToolbox& tb) { tb.mem_.disposePtr(tb.argU32(0)); });
    reg("GetPtrSize",      [](PPCToolbox& tb) { tb.retU32(tb.mem_.getPtrSize(tb.argU32(0))); });
    reg("SetPtrSize",      [](PPCToolbox& tb) { tb.mem_.setPtrSize(tb.argU32(0), tb.argU32(1)); });
    reg("NewHandle",       [](PPCToolbox& tb) { tb.retU32(tb.mem_.newHandle(tb.argU32(0), false)); });
    reg("NewHandleSys",    [](PPCToolbox& tb) { tb.retU32(tb.mem_.newHandle(tb.argU32(0), false)); });
    reg("NewHandleClear",  [](PPCToolbox& tb) { tb.retU32(tb.mem_.newHandle(tb.argU32(0), true)); });
    reg("NewHandleSysClear",[](PPCToolbox& tb){ tb.retU32(tb.mem_.newHandle(tb.argU32(0), true)); });
    reg("NewEmptyHandle",  [](PPCToolbox& tb) { tb.retU32(tb.mem_.newEmptyHandle()); });
    reg("DisposeHandle",   [](PPCToolbox& tb) { tb.mem_.disposeHandle(tb.argU32(0)); });
    reg("DisposHandle",    [](PPCToolbox& tb) { tb.mem_.disposeHandle(tb.argU32(0)); });
    reg("GetHandleSize",   [](PPCToolbox& tb) { tb.retU32(tb.mem_.getHandleSize(tb.argU32(0))); });
    reg("SetHandleSize",   [](PPCToolbox& tb) { tb.mem_.setHandleSize(tb.argU32(0), tb.argU32(1)); });
    reg("HLock",           [](PPCToolbox& tb) { tb.mem_.hLock(tb.argU32(0)); });
    struct MemHelper {
        static bool validHandle(uint32_t h) {
            h &= 0x00FFFFFFu;
            return h >= MASTER_PTR_BASE && h < MASTER_PTR_BASE + MASTER_PTR_COUNT * 4u;
        }
        static void setNilErr(PPCToolbox& tb) {
            tb.mem_.setMemErr(-109); // nilHandleErr
            tb.mem_.write16(lm::MemErr, static_cast<uint16_t>(-109));
        }
        static void safeBlockMove(PPCToolbox& tb) {
            int32_t cnt = tb.argI32(2);
            if (cnt > 0) tb.mem_.blockMove(tb.argU32(0), tb.argU32(1), static_cast<uint32_t>(cnt));
            tb.mem_.setMemErr(0);
            tb.mem_.write16(lm::MemErr, 0u);
        }
    };
    reg("HLockHi",         [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        if (!MemHelper::validHandle(h)) { MemHelper::setNilErr(tb); return; }
        tb.mem_.moveHHi(h);
        tb.mem_.hLock(h);
    });
    reg("HUnlock",         [](PPCToolbox& tb) { tb.mem_.hUnlock(tb.argU32(0)); });
    reg("HPurge",          [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        if (!MemHelper::validHandle(h)) { MemHelper::setNilErr(tb); return; }
        tb.mem_.hPurge(h);
    });
    reg("HNoPurge",        [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        if (!MemHelper::validHandle(h)) { MemHelper::setNilErr(tb); return; }
        tb.mem_.hNoPurge(h);
    });
    reg("EmptyHandle",     [](PPCToolbox& tb) { tb.mem_.emptyHandle(tb.argU32(0)); });
    reg("MoveHHi",         [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        if (!MemHelper::validHandle(h)) { MemHelper::setNilErr(tb); return; }
        tb.mem_.moveHHi(h);
    });
    reg("HGetState",       [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        if (!MemHelper::validHandle(h)) { MemHelper::setNilErr(tb); tb.retI32(-109); return; }
        tb.mem_.setMemErr(0);
        tb.mem_.write16(lm::MemErr, 0u);
        tb.retI32(static_cast<int8_t>(tb.mem_.hGetState(h)));
    });
    reg("HSetState",       [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        if (!MemHelper::validHandle(h)) { MemHelper::setNilErr(tb); return; }
        tb.mem_.hSetState(h, static_cast<uint8_t>(tb.argU32(1)));
    });
    reg("BlockMove",             [](PPCToolbox& tb) { MemHelper::safeBlockMove(tb); });
    reg("BlockMoveData",         [](PPCToolbox& tb) { MemHelper::safeBlockMove(tb); });
    reg("BlockMoveUncached",     [](PPCToolbox& tb) { MemHelper::safeBlockMove(tb); });
    reg("BlockMoveDataUncached", [](PPCToolbox& tb) { MemHelper::safeBlockMove(tb); });
    reg("FreeMem",         [](PPCToolbox& tb) { tb.retU32(tb.mem_.freeMem()); });
    reg("MaxBlock",        [](PPCToolbox& tb) { tb.retU32(tb.mem_.maxBlock()); });
    reg("CompactMem",      [](PPCToolbox& tb) { tb.retU32(tb.mem_.compactMem(tb.argU32(0))); });
    reg("PurgeMem",        [](PPCToolbox& tb) { tb.retU32(tb.mem_.purgeMem(tb.argU32(0))); });
    reg("MaxApplZone",     [](PPCToolbox&) {});
    reg("MoreMasters",     [](PPCToolbox&) {});
    reg("MemError",        [](PPCToolbox& tb) { tb.retI16(tb.mem_.lastMemErr()); });
    reg("TempNewHandle",   [](PPCToolbox& tb) {
        int32_t req = tb.argI32(0);
        uint32_t errPtr = tb.argU32(1);
        if (req < 0 || static_cast<uint32_t>(req) > 0x00F00000u) {
            tb.mem_.setMemErr(-108);
            tb.mem_.write16(lm::MemErr, static_cast<uint16_t>(-108));
            if (errPtr) tb.mem_.write16(errPtr, static_cast<uint16_t>(-108));
            tb.retU32(0u);
            return;
        }
        uint32_t h = tb.mem_.newHandle(static_cast<uint32_t>(req), false);
        int16_t err = h ? 0 : -108;
        tb.mem_.setMemErr(err);
        tb.mem_.write16(lm::MemErr, static_cast<uint16_t>(err));
        if (errPtr) tb.mem_.write16(errPtr, static_cast<uint16_t>(err));
        tb.retU32(h);
    });
    reg("TempFreeMem",     [](PPCToolbox& tb) { tb.retU32(tb.mem_.freeMem()); });
    reg("TempMaxMem",      [](PPCToolbox& tb) {
        uint32_t growPtr = tb.argU32(0);
        if (growPtr) tb.mem_.write32(growPtr, 0u);
        tb.retU32(tb.mem_.maxBlock());
    });
    reg("TempHLock",       [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        int16_t err = (h && tb.mem_.derefHandle(h)) ? 0 : -109; // nilHandleErr
        if (err == 0) tb.mem_.hLock(h);
        tb.mem_.setMemErr(err);
        tb.mem_.write16(lm::MemErr, static_cast<uint16_t>(err));
        if (tb.argU32(1)) tb.mem_.write16(tb.argU32(1), static_cast<uint16_t>(err));
    });
    reg("TempHUnlock",     [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        int16_t err = (h && tb.mem_.derefHandle(h)) ? 0 : -109; // nilHandleErr
        if (err == 0) tb.mem_.hUnlock(h);
        tb.mem_.setMemErr(err);
        tb.mem_.write16(lm::MemErr, static_cast<uint16_t>(err));
        if (tb.argU32(1)) tb.mem_.write16(tb.argU32(1), static_cast<uint16_t>(err));
    });
    reg("TempDisposeHandle",[](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        int16_t err = (h && tb.mem_.derefHandle(h)) ? 0 : -109; // nilHandleErr
        if (err == 0) tb.mem_.disposeHandle(h);
        tb.mem_.setMemErr(err);
        tb.mem_.write16(lm::MemErr, static_cast<uint16_t>(err));
        if (tb.argU32(1)) tb.mem_.write16(tb.argU32(1), static_cast<uint16_t>(err));
    });
    reg("PtrToHand", [](PPCToolbox& tb) {
        uint32_t src = tb.argU32(0), dstHPtr = tb.argU32(1);
        int32_t sz = tb.argI32(2);
        if (sz < 0 || !dstHPtr) {
            tb.mem_.setMemErr(-108); tb.mem_.write16(lm::MemErr, static_cast<uint16_t>(-108));
            tb.retI16(-108); return;
        }
        uint32_t h = tb.mem_.newHandle(static_cast<uint32_t>(sz), false);
        if (!h) {
            tb.mem_.setMemErr(-108); tb.mem_.write16(lm::MemErr, static_cast<uint16_t>(-108));
            tb.mem_.write32(dstHPtr, 0u);
            tb.retI16(-108); return;
        }
        if (sz > 0 && src) tb.mem_.blockMove(src, tb.mem_.derefHandle(h), static_cast<uint32_t>(sz));
        tb.mem_.write32(dstHPtr, h);
        tb.mem_.setMemErr(0); tb.mem_.write16(lm::MemErr, 0u);
        tb.retI16(0);
    });
    reg("PtrToXHand", [](PPCToolbox& tb) {
        uint32_t src = tb.argU32(0), h = tb.argU32(1);
        int32_t sz = tb.argI32(2);
        if (!h || !tb.mem_.derefHandle(h)) {
            tb.mem_.setMemErr(-109); tb.mem_.write16(lm::MemErr, static_cast<uint16_t>(-109));
            tb.retI16(-109); return;
        }
        if (sz < 0 || !tb.mem_.setHandleSize(h, static_cast<uint32_t>(sz))) {
            tb.mem_.setMemErr(-108); tb.mem_.write16(lm::MemErr, static_cast<uint16_t>(-108));
            tb.retI16(-108); return;
        }
        if (sz > 0 && src) tb.mem_.blockMove(src, tb.mem_.derefHandle(h), static_cast<uint32_t>(sz));
        tb.mem_.setMemErr(0); tb.mem_.write16(lm::MemErr, 0u);
        tb.retI16(0);
    });
    reg("HandToHand", [](PPCToolbox& tb) {
        uint32_t hPtr = tb.argU32(0);
        uint32_t oldH = hPtr ? tb.mem_.read32(hPtr) : 0u;
        if (!oldH || !tb.mem_.derefHandle(oldH)) {
            tb.mem_.setMemErr(-109); tb.mem_.write16(lm::MemErr, static_cast<uint16_t>(-109));
            tb.retI16(-109); return;
        }
        uint32_t sz = tb.mem_.getHandleSize(oldH);
        uint32_t newH = tb.mem_.newHandle(sz, false);
        if (!newH) {
            tb.mem_.setMemErr(-108); tb.mem_.write16(lm::MemErr, static_cast<uint16_t>(-108));
            tb.retI16(-108); return;
        }
        if (sz > 0u) tb.mem_.blockMove(tb.mem_.derefHandle(oldH), tb.mem_.derefHandle(newH), sz);
        tb.mem_.write32(hPtr, newH);
        tb.mem_.setMemErr(0); tb.mem_.write16(lm::MemErr, 0u);
        tb.retI16(0);
    });
    reg("HandAndHand", [](PPCToolbox& tb) {
        uint32_t h1 = tb.argU32(0), h2 = tb.argU32(1);
        if (!h1 || !tb.mem_.derefHandle(h1) || !h2 || !tb.mem_.derefHandle(h2)) {
            tb.mem_.setMemErr(-109); tb.mem_.write16(lm::MemErr, static_cast<uint16_t>(-109));
            tb.retI16(-109); return;
        }
        uint32_t sz1 = tb.mem_.getHandleSize(h1), sz2 = tb.mem_.getHandleSize(h2);
        std::vector<uint8_t> copy1(sz1);
        if (sz1 > 0u) tb.mem_.readBytes(tb.mem_.derefHandle(h1), copy1.data(), sz1);
        if (!tb.mem_.setHandleSize(h2, sz2 + sz1)) {
            tb.mem_.setMemErr(-108); tb.mem_.write16(lm::MemErr, static_cast<uint16_t>(-108));
            tb.retI16(-108); return;
        }
        if (sz1 > 0u) tb.mem_.writeBytes(tb.mem_.derefHandle(h2) + sz2, copy1.data(), sz1);
        tb.mem_.setMemErr(0); tb.mem_.write16(lm::MemErr, 0u);
        tb.retI16(0);
    });
    reg("PtrAndHand", [](PPCToolbox& tb) {
        uint32_t ptr = tb.argU32(0), h = tb.argU32(1);
        int32_t sz = tb.argI32(2);
        if (!h || !tb.mem_.derefHandle(h)) {
            tb.mem_.setMemErr(-109); tb.mem_.write16(lm::MemErr, static_cast<uint16_t>(-109));
            tb.retI16(-109); return;
        }
        uint32_t oldSz = tb.mem_.getHandleSize(h);
        if (sz < 0 || !tb.mem_.setHandleSize(h, oldSz + static_cast<uint32_t>(sz))) {
            tb.mem_.setMemErr(-108); tb.mem_.write16(lm::MemErr, static_cast<uint16_t>(-108));
            tb.retI16(-108); return;
        }
        if (sz > 0 && ptr) tb.mem_.blockMove(ptr, tb.mem_.derefHandle(h) + oldSz, static_cast<uint32_t>(sz));
        tb.mem_.setMemErr(0); tb.mem_.write16(lm::MemErr, 0u);
        tb.retI16(0);
    });
    // Munger(Handle h, long offset, const void* ptr1, long len1, const void* ptr2, long len2) -> long
    reg("Munger", [](PPCToolbox& tb) {
        uint32_t h      = tb.argU32(0);
        int32_t  offset = tb.argI32(1);
        uint32_t ptr1   = tb.argU32(2);
        int32_t  len1   = tb.argI32(3);
        uint32_t ptr2   = tb.argU32(4);
        int32_t  len2   = tb.argI32(5);
        int32_t result = -1;
        if (h && tb.mem_.derefHandle(h) && offset >= 0 && static_cast<uint32_t>(offset) <= tb.mem_.getHandleSize(h)) {
            uint32_t curSz = tb.mem_.getHandleSize(h);
            uint32_t p = tb.mem_.derefHandle(h);
            std::vector<uint8_t> buf(curSz);
            if (curSz > 0u) tb.mem_.readBytes(p, buf.data(), curSz);
            int32_t matchPos = -1, matchLen = 0;
            if (ptr1 == 0u) {
                matchPos = std::min<int32_t>(offset, static_cast<int32_t>(curSz));
                matchLen = (len1 < 0) ? (static_cast<int32_t>(curSz) - matchPos)
                                      : std::min<int32_t>(len1, static_cast<int32_t>(curSz) - matchPos);
            } else if (len1 == 0) {
                matchPos = std::min<int32_t>(offset, static_cast<int32_t>(curSz));
                matchLen = 0;
            } else if (len1 > 0 && static_cast<uint32_t>(offset) < curSz) {
                std::vector<uint8_t> needle(static_cast<size_t>(len1));
                tb.mem_.readBytes(ptr1, needle.data(), static_cast<uint32_t>(len1));
                for (uint32_t i = static_cast<uint32_t>(offset); i + static_cast<uint32_t>(len1) <= curSz; ++i) {
                    if (std::memcmp(buf.data() + i, needle.data(), static_cast<size_t>(len1)) == 0) {
                        matchPos = static_cast<int32_t>(i);
                        matchLen = len1;
                        break;
                    }
                }
            }
            if (matchPos >= 0) {
                if (ptr2 == 0u) {
                    result = matchPos; // Find-only mode
                } else {
                    std::vector<uint8_t> repl(static_cast<size_t>(std::max<int32_t>(0, len2)));
                    if (!repl.empty()) tb.mem_.readBytes(ptr2, repl.data(), static_cast<uint32_t>(repl.size()));
                    buf.erase(buf.begin() + matchPos, buf.begin() + matchPos + matchLen);
                    buf.insert(buf.begin() + matchPos, repl.begin(), repl.end());
                    if (tb.mem_.setHandleSize(h, static_cast<uint32_t>(buf.size()))) {
                        uint32_t np = tb.mem_.derefHandle(h);
                        if (np && !buf.empty()) tb.mem_.writeBytes(np, buf.data(), static_cast<uint32_t>(buf.size()));
                        result = matchPos + static_cast<int32_t>(repl.size());
                        tb.mem_.setMemErr(0); tb.mem_.write16(lm::MemErr, 0u);
                    } else {
                        tb.mem_.setMemErr(-108); tb.mem_.write16(lm::MemErr, static_cast<uint16_t>(-108));
                    }
                }
            }
        }
        tb.retI32(result);
    });

    // Low-Memory accessors
    reg("LMGetMemErr",     [](PPCToolbox& tb) { tb.retI16(tb.mem_.lastMemErr()); });
    reg("LMSetMemErr",     [](PPCToolbox& tb) { tb.mem_.setMemErr(tb.argI16(0)); });
    reg("LMGetTicks",      [](PPCToolbox& tb) { tb.retU32(tb.ticks_); });
    reg("LMGetMBarHeight", [](PPCToolbox& tb) { tb.retI16(static_cast<int16_t>(tb.mem_.read16(lm::MBarHeight))); });
    reg("LMSetMBarHeight", [](PPCToolbox& tb) { tb.mem_.write16(lm::MBarHeight, tb.argU16(0)); });
    reg("LMGetScrnBase",   [](PPCToolbox& tb) { tb.retU32(tb.mem_.activeScreenBase()); });
    reg("LMGetScrHRes",    [](PPCToolbox& tb) { tb.retI16(72); });
    reg("LMGetScrVRes",    [](PPCToolbox& tb) { tb.retI16(72); });
    reg("LMGetTime",       [](PPCToolbox& tb) { tb.retU32(static_cast<uint32_t>(std::time(nullptr)) + 2082844800u); });
    reg("LMGetRndSeed",    [](PPCToolbox& tb) { tb.retU32(tb.mem_.read32(lm::RndSeed)); });
    reg("LMSetRndSeed",    [](PPCToolbox& tb) { tb.mem_.write32(lm::RndSeed, tb.argU32(0)); });
    reg("LMGetCurApName",  [](PPCToolbox& tb) { tb.retU32(lm::CurApName); });
    reg("LMGetSysFontFam", [](PPCToolbox& tb) { tb.retI16(FONT_CHICAGO); });
    reg("LMGetSysFontSize",[](PPCToolbox& tb) { tb.retI16(12); });
    reg("LMGetKeyThresh",  [](PPCToolbox& tb) { tb.retI16(16); });
    reg("LMGetFractEnable",[](PPCToolbox& tb) { tb.retU32(0); });
    reg("LMSetFractEnable",[](PPCToolbox&) {});
    reg("LMGetHiliteMode", [](PPCToolbox& tb) { tb.retU32(0xFFu); });
    reg("LMSetHiliteMode", [](PPCToolbox&) {});

    // ---- QuickDraw & Color QuickDraw ----
    reg("InitGraf", [](PPCToolbox& tb) {
        uint32_t tp = tb.argU32(0);
        if (tp) {
            // Exact Classic Mac QDGlobals layout relative to &qd.thePort:
            //   tp - 126: randSeed, tp - 122: screenBits (bounds at tp - 116),
            //   tp - 108: arrow, tp - 40..-8: dkGray/ltGray/gray/black/white, tp + 0: thePort
            tb.mem_.write32(tp, tb.screenPort_);
            if (tp >= 126u) {
                tb.mem_.write32(tp - 126u, 1u);
                tb.mem_.write32(tp - 122u, tb.mem_.activeScreenBase());
                tb.mem_.write16(tp - 118u, static_cast<uint16_t>(tb.mem_.activeScreenRowBytes()));
                tb.mem_.writeRect(tp - 116u, {0, 0,
                    static_cast<int16_t>(tb.mem_.screenHeight()),
                    static_cast<int16_t>(tb.mem_.screenWidth())});
                const MacCursor& arr = QuickDraw::standardCursor(CURSOR_ARROW);
                for (int i = 0; i < 16; ++i) tb.mem_.write16(tp - 108u + i * 2u, arr.data[i]);
                for (int i = 0; i < 16; ++i) tb.mem_.write16(tp - 76u  + i * 2u, arr.mask[i]);
                tb.mem_.write16(tp - 44u, static_cast<uint16_t>(arr.hotV));
                tb.mem_.write16(tp - 42u, static_cast<uint16_t>(arr.hotH));
                tb.mem_.writeBytes(tp - 40u, QuickDraw::PAT_DKGRAY.data(), 8);
                tb.mem_.writeBytes(tp - 32u, QuickDraw::PAT_LTGRAY.data(), 8);
                tb.mem_.writeBytes(tp - 24u, QuickDraw::PAT_GRAY.data(),   8);
                tb.mem_.writeBytes(tp - 16u, QuickDraw::PAT_BLACK.data(),  8);
                tb.mem_.writeBytes(tp - 8u,  QuickDraw::PAT_WHITE.data(),  8);
            }
        }
        tb.currentPort_ = tb.screenPort_;
        tb.cqd_.syncQuickDrawFromPort(tb.currentPort_);
    });
    reg("OpenPort", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        MacRect r = {0, 0, static_cast<int16_t>(tb.mem_.screenHeight()), static_cast<int16_t>(tb.mem_.screenWidth())};
        tb.cqd_.initCGrafPort(p, r, r, tb.cqd_.mainPixMap());
        tb.currentPort_ = p;
        tb.cqd_.syncQuickDrawFromPort(p);
    });
    reg("InitPort",  [](PPCToolbox& tb) { tb.cqd_.syncQuickDrawFromPort(tb.argU32(0)); });
    reg("ClosePort", [](PPCToolbox&) {});
    reg("OpenCPort", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        MacRect r = {0, 0, static_cast<int16_t>(tb.mem_.screenHeight()), static_cast<int16_t>(tb.mem_.screenWidth())};
        tb.cqd_.initCGrafPort(p, r, r, 0u);
        tb.currentPort_ = p;
        tb.cqd_.syncQuickDrawFromPort(p);
    });
    reg("InitCPort",  [](PPCToolbox& tb) { tb.cqd_.syncQuickDrawFromPort(tb.argU32(0)); });
    reg("CloseCPort", [](PPCToolbox& tb) { tb.cqd_.closeCGrafPort(tb.argU32(0)); });
    reg("SetPort", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        if (p) {
            tb.currentPort_ = p;
            if (tb.qdGlobalsAddr_) tb.mem_.write32(tb.qdGlobalsAddr_ + 202u, p);
            tb.cqd_.syncQuickDrawFromPort(p);
        }
    });
    reg("GetPort", [](PPCToolbox& tb) {
        uint32_t out = tb.argU32(0);
        if (out) tb.mem_.write32(out, tb.currentPort_);
    });
    reg("SetOrigin", [](PPCToolbox& tb) {
        int16_t h = tb.argI16(0), v = tb.argI16(1);
        if (tb.currentPort_) {
            MacRect pr = tb.mem_.readRect(tb.currentPort_ + 16u);
            int16_t dh = static_cast<int16_t>(h - pr.left);
            int16_t dv = static_cast<int16_t>(v - pr.top);
            MacRect nb = tb.cqd_.getPortBounds(tb.currentPort_);
            nb.left += dh; nb.right += dh; nb.top += dv; nb.bottom += dv;
            tb.cqd_.setPortBounds(tb.currentPort_, nb);
            pr.left += dh; pr.right += dh; pr.top += dv; pr.bottom += dv;
            tb.mem_.writeRect(tb.currentPort_ + 16u, pr);
            tb.cqd_.syncQuickDrawFromPort(tb.currentPort_);
        }
    });
    reg("ClipRect", [](PPCToolbox& tb) {
        uint32_t rPtr = tb.argU32(0);
        if (tb.currentPort_ && rPtr) {
            MacRect r = tb.mem_.readRect(rPtr);
            uint32_t clipH = tb.mem_.read32(tb.currentPort_ + 28u);
            if (!clipH) { clipH = tb.createRectRegion(r); tb.mem_.write32(tb.currentPort_ + 28u, clipH); }
            else tb.setRegionRect(clipH, r);
            tb.cqd_.syncQuickDrawFromPort(tb.currentPort_);
        }
    });
    reg("GetClip", [](PPCToolbox& tb) {
        uint32_t dstRgn = tb.argU32(0);
        if (tb.currentPort_ && dstRgn) {
            uint32_t clipH = tb.mem_.read32(tb.currentPort_ + 28u);
            tb.qd_.copyRgn(clipH, dstRgn);
        }
    });
    reg("SetClip", [](PPCToolbox& tb) {
        uint32_t srcRgn = tb.argU32(0);
        if (tb.currentPort_ && srcRgn) {
            uint32_t clipH = tb.mem_.read32(tb.currentPort_ + 28u);
            if (!clipH) { clipH = tb.createRectRegion({0, 0, 0, 0}); tb.mem_.write32(tb.currentPort_ + 28u, clipH); }
            tb.qd_.copyRgn(srcRgn, clipH);
            tb.cqd_.syncQuickDrawFromPort(tb.currentPort_);
        }
    });
    reg("LocalToGlobal", [](PPCToolbox& tb) {
        uint32_t ptPtr = tb.argU32(0);
        if (ptPtr && tb.currentPort_) {
            MacPoint pt = tb.mem_.readPoint(ptPtr);
            MacRect b = tb.cqd_.getPortBounds(tb.currentPort_);
            pt.h = static_cast<int16_t>(pt.h - b.left);
            pt.v = static_cast<int16_t>(pt.v - b.top);
            tb.mem_.writePoint(ptPtr, pt);
        }
    });
    reg("GlobalToLocal", [](PPCToolbox& tb) {
        uint32_t ptPtr = tb.argU32(0);
        if (ptPtr && tb.currentPort_) {
            MacPoint pt = tb.mem_.readPoint(ptPtr);
            MacRect b = tb.cqd_.getPortBounds(tb.currentPort_);
            pt.h = static_cast<int16_t>(pt.h + b.left);
            pt.v = static_cast<int16_t>(pt.v + b.top);
            tb.mem_.writePoint(ptPtr, pt);
        }
    });
    reg("PenNormal", [](PPCToolbox& tb) { tb.qd_.penNormal(); tb.cqd_.syncPortFromQuickDraw(tb.currentPort_); });
    reg("PenSize",   [](PPCToolbox& tb) {
        int16_t w = tb.argI16(0), h = tb.argI16(1);
        tb.qd_.state().penW = w; tb.qd_.state().penH = h;
        tb.cqd_.syncPortFromQuickDraw(tb.currentPort_);
        if (tb.cqd_.isRecordingPicture()) tb.cqd_.picRecordPenSize(w, h);
    });
    reg("PenMode",   [](PPCToolbox& tb) {
        int16_t m = tb.argI16(0);
        tb.qd_.state().penMode = m;
        tb.cqd_.syncPortFromQuickDraw(tb.currentPort_);
        if (tb.cqd_.isRecordingPicture()) tb.cqd_.picRecordPenMode(m);
    });
    reg("PenPat",    [](PPCToolbox& tb) {
        Pattern p{}; tb.mem_.readBytes(tb.argU32(0), p.data(), 8);
        tb.qd_.state().penPat = p;
        tb.cqd_.setPortPenPat(tb.currentPort_, p);
        if (tb.cqd_.isRecordingPicture()) tb.cqd_.picRecordPenPat(p);
    });
    reg("BackPat",   [](PPCToolbox& tb) {
        Pattern p{}; tb.mem_.readBytes(tb.argU32(0), p.data(), 8);
        tb.qd_.state().backPat = p;
        tb.cqd_.setPortBackPat(tb.currentPort_, p);
        if (tb.cqd_.isRecordingPicture()) tb.cqd_.picRecordBackPat(p);
    });
    reg("HidePen",   [](PPCToolbox& tb) { --tb.qd_.state().pnVis; if (tb.currentPort_) tb.cqd_.syncPortFromQuickDraw(tb.currentPort_); });
    reg("ShowPen",   [](PPCToolbox& tb) { ++tb.qd_.state().pnVis; if (tb.currentPort_) tb.cqd_.syncPortFromQuickDraw(tb.currentPort_); });
    reg("GetPen",    [](PPCToolbox& tb) { if (tb.argU32(0)) tb.mem_.writePoint(tb.argU32(0), tb.qd_.state().penLoc); });
    reg("GetPenState", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        if (!p) return;
        const auto& s = tb.qd_.state();
        tb.mem_.writePoint(p + 0u, s.penLoc);
        tb.mem_.write16(p + 4u, static_cast<uint16_t>(s.penH));
        tb.mem_.write16(p + 6u, static_cast<uint16_t>(s.penW));
        tb.mem_.write16(p + 8u, static_cast<uint16_t>(s.penMode));
        tb.mem_.writeBytes(p + 10u, s.penPat.data(), 8u);
    });
    reg("SetPenState", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        if (!p) return;
        auto& s = tb.qd_.state();
        s.penLoc  = tb.mem_.readPoint(p + 0u);
        s.penH    = static_cast<int16_t>(tb.mem_.read16(p + 4u));
        s.penW    = static_cast<int16_t>(tb.mem_.read16(p + 6u));
        s.penMode = static_cast<int16_t>(tb.mem_.read16(p + 8u));
        tb.mem_.readBytes(p + 10u, s.penPat.data(), 8u);
        tb.cqd_.syncPortFromQuickDraw(tb.currentPort_);
    });
    reg("MoveTo",    [](PPCToolbox& tb) {
        tb.qd_.moveTo(tb.argI16(0), tb.argI16(1));
        tb.cqd_.syncPortFromQuickDraw(tb.currentPort_);
    });
    reg("Move",      [](PPCToolbox& tb) {
        tb.qd_.move(tb.argI16(0), tb.argI16(1));
        tb.cqd_.syncPortFromQuickDraw(tb.currentPort_);
    });
    reg("LineTo",    [](PPCToolbox& tb) {
        MacPoint from = tb.qd_.state().penLoc;
        MacPoint to   = {tb.argI16(1), tb.argI16(0)};
        if (tb.openPolyHandle_) {
            if (tb.polyPoints_.empty()) tb.polyPoints_.push_back(from);
            tb.polyPoints_.push_back(to);
        }
        if (tb.cqd_.isRecordingPicture()) {
            tb.cqd_.picRecordLine(from, to);
            tb.qd_.moveTo(to.h, to.v);
            tb.cqd_.syncPortFromQuickDraw(tb.currentPort_);
            return;
        }
        tb.qd_.lineTo(to.h, to.v);
        tb.cqd_.syncPortFromQuickDraw(tb.currentPort_);
    });
    reg("Line",      [](PPCToolbox& tb) {
        MacPoint from = tb.qd_.state().penLoc;
        MacPoint to   = {static_cast<int16_t>(from.v + tb.argI16(1)),
                         static_cast<int16_t>(from.h + tb.argI16(0))};
        if (tb.openPolyHandle_) {
            if (tb.polyPoints_.empty()) tb.polyPoints_.push_back(from);
            tb.polyPoints_.push_back(to);
        }
        if (tb.cqd_.isRecordingPicture()) {
            tb.cqd_.picRecordLine(from, to);
            tb.qd_.moveTo(to.h, to.v);
            tb.cqd_.syncPortFromQuickDraw(tb.currentPort_);
            return;
        }
        tb.qd_.line(tb.argI16(0), tb.argI16(1));
        tb.cqd_.syncPortFromQuickDraw(tb.currentPort_);
    });

    // Geometry utilities
    reg("SetRect", [](PPCToolbox& tb) {
        uint32_t r = tb.argU32(0);
        if (r) tb.mem_.writeRect(r, {tb.argI16(2), tb.argI16(1), tb.argI16(4), tb.argI16(3)});
    });
    reg("OffsetRect", [](PPCToolbox& tb) {
        uint32_t rPtr = tb.argU32(0);
        int16_t dh = tb.argI16(1), dv = tb.argI16(2);
        if (rPtr) {
            MacRect r = tb.mem_.readRect(rPtr);
            r.left += dh; r.right += dh; r.top += dv; r.bottom += dv;
            tb.mem_.writeRect(rPtr, r);
        }
    });
    reg("InsetRect", [](PPCToolbox& tb) {
        uint32_t rPtr = tb.argU32(0);
        int16_t dh = tb.argI16(1), dv = tb.argI16(2);
        if (rPtr) {
            MacRect r = tb.mem_.readRect(rPtr);
            r.left += dh; r.right -= dh; r.top += dv; r.bottom -= dv;
            if (r.right < r.left) r.left = r.right = 0;
            if (r.bottom < r.top) r.top = r.bottom = 0;
            tb.mem_.writeRect(rPtr, r);
        }
    });
    reg("SectRect", [](PPCToolbox& tb) {
        MacRect a = tb.mem_.readRect(tb.argU32(0));
        MacRect b = tb.mem_.readRect(tb.argU32(1));
        MacRect o = {std::max(a.top, b.top), std::max(a.left, b.left),
                     std::min(a.bottom, b.bottom), std::min(a.right, b.right)};
        bool nonEmpty = !o.empty();
        if (!nonEmpty) o = {0, 0, 0, 0};
        if (tb.argU32(2)) tb.mem_.writeRect(tb.argU32(2), o);
        tb.retBool(nonEmpty);
    });
    reg("UnionRect", [](PPCToolbox& tb) {
        MacRect a = tb.mem_.readRect(tb.argU32(0));
        MacRect b = tb.mem_.readRect(tb.argU32(1));
        MacRect o = {std::min(a.top, b.top), std::min(a.left, b.left),
                     std::max(a.bottom, b.bottom), std::max(a.right, b.right)};
        if (tb.argU32(2)) tb.mem_.writeRect(tb.argU32(2), o);
    });
    reg("PtInRect", [](PPCToolbox& tb) {
        MacPoint pt = unpackPoint(tb.argU32(0));
        MacRect r = tb.mem_.readRect(tb.argU32(1));
        tb.retBool(r.contains(pt.h, pt.v));
    });
    reg("EqualRect", [](PPCToolbox& tb) {
        MacRect a = tb.mem_.readRect(tb.argU32(0));
        MacRect b = tb.mem_.readRect(tb.argU32(1));
        tb.retBool(a.top == b.top && a.left == b.left && a.bottom == b.bottom && a.right == b.right);
    });
    reg("EmptyRect", [](PPCToolbox& tb) { tb.retBool(tb.mem_.readRect(tb.argU32(0)).empty()); });
    reg("SetPt", [](PPCToolbox& tb) {
        if (tb.argU32(0)) tb.mem_.writePoint(tb.argU32(0), {tb.argI16(2), tb.argI16(1)});
    });
    reg("AddPt", [](PPCToolbox& tb) {
        MacPoint src = unpackPoint(tb.argU32(0));
        uint32_t dstPtr = tb.argU32(1);
        if (dstPtr) {
            MacPoint dst = tb.mem_.readPoint(dstPtr);
            dst.h = static_cast<int16_t>(dst.h + src.h);
            dst.v = static_cast<int16_t>(dst.v + src.v);
            tb.mem_.writePoint(dstPtr, dst);
        }
    });
    reg("SubPt", [](PPCToolbox& tb) {
        MacPoint src = unpackPoint(tb.argU32(0));
        uint32_t dstPtr = tb.argU32(1);
        if (dstPtr) {
            MacPoint dst = tb.mem_.readPoint(dstPtr);
            dst.h = static_cast<int16_t>(dst.h - src.h);
            dst.v = static_cast<int16_t>(dst.v - src.v);
            tb.mem_.writePoint(dstPtr, dst);
        }
    });
    reg("EqualPt", [](PPCToolbox& tb) {
        tb.retBool(tb.argU32(0) == tb.argU32(1));
    });

    // Shapes (with QuickDraw QDProcs / CQDProcs custom bottleneck dispatch!)
    auto dispatchRectVerb = [](PPCToolbox& tb, uint8_t verb, uint32_t rPtr) -> bool {
        if (!tb.cqd_.customPortProc(tb.currentPort_, ColorQD::QDProcSlot::Rect)) return false;
        uint32_t a[2] = {verb, rPtr}, ret = 0u;
        return tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Rect, a, 2, ret);
    };
    auto dispatchOvalVerb = [](PPCToolbox& tb, uint8_t verb, uint32_t rPtr) -> bool {
        if (!tb.cqd_.customPortProc(tb.currentPort_, ColorQD::QDProcSlot::Oval)) return false;
        uint32_t a[2] = {verb, rPtr}, ret = 0u;
        return tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Oval, a, 2, ret);
    };
    auto dispatchRRectVerb = [](PPCToolbox& tb, uint8_t verb, uint32_t rPtr, int16_t ow, int16_t oh) -> bool {
        if (!tb.cqd_.customPortProc(tb.currentPort_, ColorQD::QDProcSlot::RRect)) return false;
        uint32_t a[4] = {verb, rPtr, static_cast<uint16_t>(ow), static_cast<uint16_t>(oh)}, ret = 0u;
        return tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::RRect, a, 4, ret);
    };
    auto dispatchArcVerb = [](PPCToolbox& tb, uint8_t verb, uint32_t rPtr, int16_t sa, int16_t aa) -> bool {
        if (!tb.cqd_.customPortProc(tb.currentPort_, ColorQD::QDProcSlot::Arc)) return false;
        uint32_t a[4] = {verb, rPtr, static_cast<uint16_t>(sa), static_cast<uint16_t>(aa)}, ret = 0u;
        return tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Arc, a, 4, ret);
    };
    auto dispatchRgnVerb = [](PPCToolbox& tb, uint8_t verb, uint32_t rgnH) -> bool {
        if (!tb.cqd_.customPortProc(tb.currentPort_, ColorQD::QDProcSlot::Rgn)) return false;
        uint32_t a[2] = {verb, rgnH}, ret = 0u;
        return tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Rgn, a, 2, ret);
    };
    auto dispatchPolyVerb = [](PPCToolbox& tb, uint8_t verb, uint32_t polyH) -> bool {
        if (!tb.cqd_.customPortProc(tb.currentPort_, ColorQD::QDProcSlot::Poly)) return false;
        uint32_t a[2] = {verb, polyH}, ret = 0u;
        return tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Poly, a, 2, ret);
    };
    (void)dispatchRectVerb; (void)dispatchOvalVerb; (void)dispatchRRectVerb;
    (void)dispatchArcVerb;  (void)dispatchRgnVerb;  (void)dispatchPolyVerb;

    reg("FrameRect",  [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; uint32_t a[2] = {0u, rp};
        if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Rect, a, 2, ret)) return;
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordRect(ColorQD::kQDGrafFrame, r); return; }
        tb.qd_.frameRect(r);
    });
    reg("PaintRect",  [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; uint32_t a[2] = {1u, rp};
        if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Rect, a, 2, ret)) return;
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordRect(ColorQD::kQDGrafPaint, r); return; }
        tb.qd_.paintRect(r);
    });
    reg("EraseRect",  [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; uint32_t a[2] = {2u, rp};
        if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Rect, a, 2, ret)) return;
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordRect(ColorQD::kQDGrafErase, r); return; }
        tb.qd_.eraseRect(r);
    });
    reg("InvertRect", [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; uint32_t a[2] = {3u, rp};
        if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Rect, a, 2, ret)) return;
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordRect(ColorQD::kQDGrafInvert, r); return; }
        tb.qd_.invertRect(r);
    });
    reg("FillRect",   [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; uint32_t a[2] = {4u, rp};
        Pattern p{}; tb.mem_.readBytes(tb.argU32(1), p.data(), 8);
        if (tb.cqd_.customPortProc(tb.currentPort_, ColorQD::QDProcSlot::Rect)) {
            Pattern old = tb.qd_.state().penPat; tb.qd_.state().penPat = p;
            bool ok = tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Rect, a, 2, ret);
            tb.qd_.state().penPat = old;
            if (ok) return;
        }
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordRect(ColorQD::kQDGrafFill, r, &p); return; }
        tb.qd_.fillRect(r, p);
    });
    reg("FillCRect",  [](PPCToolbox& tb) {
        tb.cqd_.fillCRect(tb.currentPort_, tb.mem_.readRect(tb.argU32(0)), tb.argU32(1));
    });
    reg("FillCOval",  [](PPCToolbox& tb) {
        tb.cqd_.fillCOval(tb.currentPort_, tb.mem_.readRect(tb.argU32(0)), tb.argU32(1));
    });
    reg("FillCRoundRect", [](PPCToolbox& tb) {
        tb.cqd_.fillCRoundRect(tb.currentPort_, tb.mem_.readRect(tb.argU32(0)), tb.argI16(1), tb.argI16(2), tb.argU32(3));
    });
    reg("FillCArc", [](PPCToolbox& tb) {
        tb.cqd_.fillCArc(tb.currentPort_, tb.mem_.readRect(tb.argU32(0)), tb.argI16(1), tb.argI16(2), tb.argU32(3));
    });
    reg("FillCRgn", [](PPCToolbox& tb) {
        tb.cqd_.fillCRgn(tb.currentPort_, tb.argU32(0), tb.argU32(1));
    });
    reg("FillCPoly", [](PPCToolbox& tb) {
        tb.cqd_.fillCPoly(tb.currentPort_, tb.argU32(0), tb.argU32(1));
    });
    reg("PenPixPat", [](PPCToolbox& tb) { tb.cqd_.penPixPat(tb.currentPort_, tb.argU32(0)); });
    reg("BackPixPat",[](PPCToolbox& tb) { tb.cqd_.backPixPat(tb.currentPort_, tb.argU32(0)); });
    reg("GetPixPat", [](PPCToolbox& tb) {
        uint32_t h = tb.vfs_.loadResourceHandle(tb.mem_, fourCC("ppat"), tb.argI16(0), false, tb.resLoadEnabled_);
        tb.retU32(h ? h : tb.cqd_.newPixPat());
    });
    reg("FrameRoundRect", [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; int16_t ow = tb.argI16(1), oh = tb.argI16(2);
        uint32_t a[4] = {0u, rp, static_cast<uint16_t>(ow), static_cast<uint16_t>(oh)};
        if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::RRect, a, 4, ret)) return;
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordRRect(ColorQD::kQDGrafFrame, r, ow, oh); return; }
        tb.qd_.frameRoundRect(r, ow, oh);
    });
    reg("PaintRoundRect", [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; int16_t ow = tb.argI16(1), oh = tb.argI16(2);
        uint32_t a[4] = {1u, rp, static_cast<uint16_t>(ow), static_cast<uint16_t>(oh)};
        if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::RRect, a, 4, ret)) return;
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordRRect(ColorQD::kQDGrafPaint, r, ow, oh); return; }
        tb.qd_.paintRoundRect(r, ow, oh);
    });
    reg("EraseRoundRect", [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; int16_t ow = tb.argI16(1), oh = tb.argI16(2);
        uint32_t a[4] = {2u, rp, static_cast<uint16_t>(ow), static_cast<uint16_t>(oh)};
        if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::RRect, a, 4, ret)) return;
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordRRect(ColorQD::kQDGrafErase, r, ow, oh); return; }
        tb.qd_.eraseRoundRect(r, ow, oh);
    });
    reg("InvertRoundRect",[](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; int16_t ow = tb.argI16(1), oh = tb.argI16(2);
        uint32_t a[4] = {3u, rp, static_cast<uint16_t>(ow), static_cast<uint16_t>(oh)};
        if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::RRect, a, 4, ret)) return;
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordRRect(ColorQD::kQDGrafInvert, r, ow, oh); return; }
        tb.qd_.invertRoundRect(r, ow, oh);
    });
    reg("FillRoundRect",  [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; int16_t ow = tb.argI16(1), oh = tb.argI16(2);
        Pattern p{}; tb.mem_.readBytes(tb.argU32(3), p.data(), 8);
        if (tb.cqd_.customPortProc(tb.currentPort_, ColorQD::QDProcSlot::RRect)) {
            uint32_t a[4] = {4u, rp, static_cast<uint16_t>(ow), static_cast<uint16_t>(oh)};
            Pattern old = tb.qd_.state().penPat; tb.qd_.state().penPat = p;
            bool ok = tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::RRect, a, 4, ret);
            tb.qd_.state().penPat = old;
            if (ok) return;
        }
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordRRect(ColorQD::kQDGrafFill, r, ow, oh, &p); return; }
        tb.qd_.fillRoundRect(r, ow, oh, p);
    });
    reg("FrameOval",  [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; uint32_t a[2] = {0u, rp};
        if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Oval, a, 2, ret)) return;
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordOval(ColorQD::kQDGrafFrame, r); return; }
        tb.qd_.frameOval(r);
    });
    reg("PaintOval",  [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; uint32_t a[2] = {1u, rp};
        if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Oval, a, 2, ret)) return;
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordOval(ColorQD::kQDGrafPaint, r); return; }
        tb.qd_.paintOval(r);
    });
    reg("EraseOval",  [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; uint32_t a[2] = {2u, rp};
        if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Oval, a, 2, ret)) return;
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordOval(ColorQD::kQDGrafErase, r); return; }
        tb.qd_.eraseOval(r);
    });
    reg("InvertOval", [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; uint32_t a[2] = {3u, rp};
        if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Oval, a, 2, ret)) return;
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordOval(ColorQD::kQDGrafInvert, r); return; }
        tb.qd_.invertOval(r);
    });
    reg("FillOval",   [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; uint32_t a[2] = {4u, rp};
        Pattern p{}; tb.mem_.readBytes(tb.argU32(1), p.data(), 8);
        if (tb.cqd_.customPortProc(tb.currentPort_, ColorQD::QDProcSlot::Oval)) {
            Pattern old = tb.qd_.state().penPat; tb.qd_.state().penPat = p;
            bool ok = tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Oval, a, 2, ret);
            tb.qd_.state().penPat = old;
            if (ok) return;
        }
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordOval(ColorQD::kQDGrafFill, r, &p); return; }
        tb.qd_.fillOval(r, p);
    });
    reg("FrameArc",   [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; int16_t sa = tb.argI16(1), aa = tb.argI16(2);
        uint32_t a[4] = {0u, rp, static_cast<uint16_t>(sa), static_cast<uint16_t>(aa)};
        if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Arc, a, 4, ret)) return;
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordArc(ColorQD::kQDGrafFrame, r, sa, aa); return; }
        tb.qd_.frameArc(r, sa, aa);
    });
    reg("PaintArc",   [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; int16_t sa = tb.argI16(1), aa = tb.argI16(2);
        uint32_t a[4] = {1u, rp, static_cast<uint16_t>(sa), static_cast<uint16_t>(aa)};
        if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Arc, a, 4, ret)) return;
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordArc(ColorQD::kQDGrafPaint, r, sa, aa); return; }
        tb.qd_.paintArc(r, sa, aa);
    });
    reg("EraseArc",   [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; int16_t sa = tb.argI16(1), aa = tb.argI16(2);
        uint32_t a[4] = {2u, rp, static_cast<uint16_t>(sa), static_cast<uint16_t>(aa)};
        if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Arc, a, 4, ret)) return;
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordArc(ColorQD::kQDGrafErase, r, sa, aa); return; }
        tb.qd_.eraseArc(r, sa, aa);
    });
    reg("InvertArc",  [](PPCToolbox& tb) {
        uint32_t rp = tb.argU32(0), ret = 0u; int16_t sa = tb.argI16(1), aa = tb.argI16(2);
        uint32_t a[4] = {3u, rp, static_cast<uint16_t>(sa), static_cast<uint16_t>(aa)};
        if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Arc, a, 4, ret)) return;
        MacRect r = tb.mem_.readRect(rp);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordArc(ColorQD::kQDGrafInvert, r, sa, aa); return; }
        tb.qd_.invertArc(r, sa, aa);
    });

    // QuickDraw Bottleneck QDProcs / CQDProcs standard routines
    reg("SetStdProcs",  [](PPCToolbox& tb) { if (tb.stdProcTvecs_[0] == 0u) tb.initStdQDProcs(); tb.cqd_.setStdProcs(tb.argU32(0)); });
    reg("SetStdCProcs", [](PPCToolbox& tb) { if (tb.stdProcTvecs_[0] == 0u) tb.initStdQDProcs(); tb.cqd_.setStdCProcs(tb.argU32(0)); });
    reg("StdText",      [](PPCToolbox& tb) { tb.cqd_.stdText(tb.argI16(0), tb.argU32(1)); });
    reg("StdLine",      [](PPCToolbox& tb) { tb.cqd_.stdLine(unpackPoint(tb.argU32(0))); });
    reg("StdRect",      [](PPCToolbox& tb) { tb.cqd_.stdRect(static_cast<uint8_t>(tb.argU32(0)), tb.mem_.readRect(tb.argU32(1))); });
    reg("StdRRect",     [](PPCToolbox& tb) { tb.cqd_.stdRRect(static_cast<uint8_t>(tb.argU32(0)), tb.mem_.readRect(tb.argU32(1)), tb.argI16(2), tb.argI16(3)); });
    reg("StdOval",      [](PPCToolbox& tb) { tb.cqd_.stdOval(static_cast<uint8_t>(tb.argU32(0)), tb.mem_.readRect(tb.argU32(1))); });
    reg("StdArc",       [](PPCToolbox& tb) { tb.cqd_.stdArc(static_cast<uint8_t>(tb.argU32(0)), tb.mem_.readRect(tb.argU32(1)), tb.argI16(2), tb.argI16(3)); });
    reg("StdPoly",      [](PPCToolbox& tb) { tb.cqd_.stdPoly(static_cast<uint8_t>(tb.argU32(0)), tb.argU32(1)); });
    reg("StdRgn",       [](PPCToolbox& tb) { tb.cqd_.stdRgn(static_cast<uint8_t>(tb.argU32(0)), tb.argU32(1)); });
    reg("StdBits",      [](PPCToolbox& tb) {
        tb.cqd_.stdBits(tb.currentPort_, tb.argU32(0), tb.mem_.readRect(tb.argU32(1)),
                        tb.mem_.readRect(tb.argU32(2)), tb.argI16(3), tb.argU32(4));
    });
    reg("StdComment",   [](PPCToolbox& tb) { tb.cqd_.stdComment(tb.argI16(0), tb.argI16(1), tb.argU32(2)); });
    reg("StdTxMeas",    [](PPCToolbox& tb) { tb.retI16(tb.cqd_.stdTxMeas(tb.argI16(0), tb.argU32(1), tb.argU32(4))); });
    reg("StdGetPic",    [](PPCToolbox&) {});
    reg("StdPutPic",    [](PPCToolbox&) {});
    reg("StdOpcode",    [](PPCToolbox&) {});
    reg("PicComment",   [](PPCToolbox& tb) {
        int16_t kind = tb.argI16(0), dSz = tb.argI16(1);
        uint32_t dH = tb.argU32(2), ret = 0u;
        uint32_t a[3] = {static_cast<uint16_t>(kind), static_cast<uint16_t>(dSz), dH};
        if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Comment, a, 3, ret)) return;
        if (tb.cqd_.isRecordingPicture()) {
            std::vector<uint8_t> tmp;
            if (dH && dSz > 0) {
                tmp.resize(static_cast<size_t>(dSz));
                uint32_t p = tb.mem_.derefHandle(dH);
                if (p) tb.mem_.readBytes(p, tmp.data(), static_cast<uint32_t>(dSz));
            }
            tb.cqd_.picRecordComment(kind, dSz, tmp.empty() ? nullptr : tmp.data());
            return;
        }
        tb.cqd_.stdComment(kind, dSz, dH);
    });

    // Authentic Complex Mac Regions & Polygons
    reg("NewRgn",     [](PPCToolbox& tb) { tb.retU32(tb.createRectRegion({0, 0, 0, 0})); });
    reg("DisposeRgn", [](PPCToolbox& tb) { tb.mem_.disposeHandle(tb.argU32(0)); });
    reg("DisposRgn",  handlerTable_["DisposeRgn"]);
    reg("SetEmptyRgn",[](PPCToolbox& tb) { tb.cqd_.setEmptyRgn(tb.argU32(0)); });
    reg("SetRectRgn", [](PPCToolbox& tb) { tb.cqd_.setRectRgn(tb.argU32(0), tb.argI16(1), tb.argI16(2), tb.argI16(3), tb.argI16(4)); });
    reg("RectRgn",    [](PPCToolbox& tb) { tb.cqd_.rectRgn(tb.argU32(0), tb.mem_.readRect(tb.argU32(1))); });
    reg("CopyRgn",    [](PPCToolbox& tb) { tb.cqd_.copyRgn(tb.argU32(0), tb.argU32(1)); });
    reg("OffsetRgn",  [](PPCToolbox& tb) { tb.cqd_.offsetRgn(tb.argU32(0), tb.argI16(1), tb.argI16(2)); });
    reg("InsetRgn",   [](PPCToolbox& tb) { tb.cqd_.insetRgn(tb.argU32(0), tb.argI16(1), tb.argI16(2)); });
    reg("MapRgn",     [](PPCToolbox& tb) { tb.cqd_.mapRgn(tb.argU32(0), tb.mem_.readRect(tb.argU32(1)), tb.mem_.readRect(tb.argU32(2))); });
    reg("SectRgn",    [](PPCToolbox& tb) { tb.cqd_.sectRgn(tb.argU32(0), tb.argU32(1), tb.argU32(2)); });
    reg("UnionRgn",   [](PPCToolbox& tb) { tb.cqd_.unionRgn(tb.argU32(0), tb.argU32(1), tb.argU32(2)); });
    reg("DiffRgn",    [](PPCToolbox& tb) { tb.cqd_.diffRgn(tb.argU32(0), tb.argU32(1), tb.argU32(2)); });
    reg("XorRgn",     [](PPCToolbox& tb) { tb.cqd_.xorRgn(tb.argU32(0), tb.argU32(1), tb.argU32(2)); });
    reg("EmptyRgn",   [](PPCToolbox& tb) { tb.retBool(tb.cqd_.emptyRgn(tb.argU32(0))); });
    reg("EqualRgn",   [](PPCToolbox& tb) { tb.retBool(tb.cqd_.equalRgn(tb.argU32(0), tb.argU32(1))); });
    reg("PtInRgn",    [](PPCToolbox& tb) { tb.retBool(tb.cqd_.ptInRgn(unpackPoint(tb.argU32(0)), tb.argU32(1))); });
    reg("RectInRgn",  [](PPCToolbox& tb) { tb.retBool(tb.cqd_.rectInRgn(tb.mem_.readRect(tb.argU32(0)), tb.argU32(1))); });
    reg("FrameRgn",   [](PPCToolbox& tb) { tb.qd_.frameRgn(tb.argU32(0)); });
    reg("PaintRgn",   [](PPCToolbox& tb) { tb.qd_.paintRgn(tb.argU32(0)); });
    reg("EraseRgn",   [](PPCToolbox& tb) { tb.qd_.eraseRgn(tb.argU32(0)); });
    reg("InvertRgn",  [](PPCToolbox& tb) { tb.qd_.invertRgn(tb.argU32(0)); });
    reg("FillRgn",    [](PPCToolbox& tb) {
        Pattern p{}; tb.mem_.readBytes(tb.argU32(1), p.data(), 8);
        tb.qd_.fillRgn(tb.argU32(0), p);
    });
    reg("OpenRgn",    [](PPCToolbox& tb) { tb.cqd_.openRgn(); });
    reg("CloseRgn",   [](PPCToolbox& tb) { tb.cqd_.closeRgn(tb.argU32(0)); });
    reg("OpenPoly",   [](PPCToolbox& tb) {
        tb.polyPoints_.clear();
        tb.openPolyHandle_ = tb.mem_.newHandle(10u, true);
        --tb.qd_.state().pnVis;
        if (tb.currentPort_) tb.cqd_.syncPortFromQuickDraw(tb.currentPort_);
        tb.retU32(tb.openPolyHandle_);
    });
    reg("ClosePoly",  [](PPCToolbox& tb) {
        if (tb.openPolyHandle_) {
            ++tb.qd_.state().pnVis;
            if (tb.currentPort_) tb.cqd_.syncPortFromQuickDraw(tb.currentPort_);
            uint32_t sz = static_cast<uint32_t>(10u + tb.polyPoints_.size() * 4u);
            if (tb.mem_.setHandleSize(tb.openPolyHandle_, sz)) {
                uint32_t p = tb.mem_.derefHandle(tb.openPolyHandle_);
                if (p) {
                    tb.mem_.write16(p + 0u, static_cast<uint16_t>(sz));
                    MacRect bbox{0, 0, 0, 0};
                    if (!tb.polyPoints_.empty()) {
                        bbox = {tb.polyPoints_[0].v, tb.polyPoints_[0].h,
                                tb.polyPoints_[0].v, tb.polyPoints_[0].h};
                        for (size_t i = 0; i < tb.polyPoints_.size(); ++i) {
                            const auto& pt = tb.polyPoints_[i];
                            bbox.top    = std::min(bbox.top, pt.v);
                            bbox.left   = std::min(bbox.left, pt.h);
                            bbox.bottom = std::max(bbox.bottom, pt.v);
                            bbox.right  = std::max(bbox.right, pt.h);
                            tb.mem_.writePoint(p + 10u + static_cast<uint32_t>(i * 4u), pt);
                        }
                    }
                    tb.mem_.writeRect(p + 2u, bbox);
                }
            }
            tb.polyPoints_.clear();
            tb.openPolyHandle_ = 0u;
        }
    });
    reg("KillPoly",   [](PPCToolbox& tb) { tb.mem_.disposeHandle(tb.argU32(0)); });
    // Polygons: spooled into an open picture (0x0070..0x0074) like StdPoly, else drawn directly
    reg("FramePoly",  [](PPCToolbox& tb) {
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordPoly(ColorQD::kQDGrafFrame, tb.argU32(0)); return; }
        tb.qd_.framePoly(tb.argU32(0));
    });
    reg("PaintPoly",  [](PPCToolbox& tb) {
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordPoly(ColorQD::kQDGrafPaint, tb.argU32(0)); return; }
        tb.qd_.paintPoly(tb.argU32(0));
    });
    reg("ErasePoly",  [](PPCToolbox& tb) {
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordPoly(ColorQD::kQDGrafErase, tb.argU32(0)); return; }
        tb.qd_.erasePoly(tb.argU32(0));
    });
    reg("InvertPoly", [](PPCToolbox& tb) {
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordPoly(ColorQD::kQDGrafInvert, tb.argU32(0)); return; }
        tb.qd_.invertPoly(tb.argU32(0));
    });
    reg("FillPoly",   [](PPCToolbox& tb) {
        Pattern p{}; tb.mem_.readBytes(tb.argU32(1), p.data(), 8);
        if (tb.cqd_.isRecordingPicture()) { tb.cqd_.picRecordPoly(ColorQD::kQDGrafFill, tb.argU32(0), &p); return; }
        tb.qd_.fillPoly(tb.argU32(0), p);
    });

    // Text
    reg("TextFont", [](PPCToolbox& tb) { tb.qd_.state().txFont = tb.argI16(0); tb.cqd_.syncPortFromQuickDraw(tb.currentPort_); });
    reg("TextFace", [](PPCToolbox& tb) { tb.qd_.state().txFace = static_cast<uint8_t>(tb.argU32(0)); tb.cqd_.syncPortFromQuickDraw(tb.currentPort_); });
    reg("TextMode", [](PPCToolbox& tb) { tb.qd_.state().txMode = tb.argI16(0); tb.cqd_.syncPortFromQuickDraw(tb.currentPort_); });
    reg("TextSize", [](PPCToolbox& tb) { tb.qd_.state().txSize = tb.argI16(0); tb.cqd_.syncPortFromQuickDraw(tb.currentPort_); });
    reg("DrawChar", [](PPCToolbox& tb) {
        uint8_t ch = static_cast<uint8_t>(tb.argU32(0));
        if (tb.cqd_.isRecordingPicture()) {
            const auto& st = tb.qd_.state();
            std::string s(1u, static_cast<char>(ch));
            tb.cqd_.picRecordText(st.txFont, st.txSize, st.txFace, st.txMode, st.penLoc, s);
            tb.qd_.move(static_cast<int16_t>(tb.qd_.charWidth(ch)), 0);
            return;
        }
        tb.qd_.drawChar(ch);
    });
    reg("DrawString", [](PPCToolbox& tb) {
        uint32_t sPtr = tb.argU32(0);
        if (sPtr && tb.cqd_.customPortProc(tb.currentPort_, ColorQD::QDProcSlot::Text)) {
            uint8_t len = tb.mem_.read8(sPtr);
            uint32_t a[4] = {len, sPtr + 1u, 0x00010001u, 0x00010001u}, ret = 0u;
            if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Text, a, 4, ret)) return;
        }
        std::string s = tb.mem_.readPString(sPtr);
        if (tb.cqd_.isRecordingPicture()) {
            const auto& st = tb.qd_.state();
            tb.cqd_.picRecordText(st.txFont, st.txSize, st.txFace, st.txMode, st.penLoc, s);
            tb.qd_.move(static_cast<int16_t>(tb.qd_.stringWidth(s)), 0);
            return;
        }
        tb.qd_.drawString(s);
    });
    reg("DrawText", [](PPCToolbox& tb) {
        uint32_t buf = tb.argU32(0); int16_t first = tb.argI16(1), count = tb.argI16(2);
        if (buf && count > 0) {
            if (tb.cqd_.customPortProc(tb.currentPort_, ColorQD::QDProcSlot::Text)) {
                uint32_t a[4] = {static_cast<uint16_t>(count), buf + static_cast<uint32_t>(first), 0x00010001u, 0x00010001u}, ret = 0u;
                if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Text, a, 4, ret)) return;
            }
            std::string s(static_cast<size_t>(count), '\0');
            tb.mem_.readBytes(buf + static_cast<uint32_t>(first), &s[0], static_cast<uint32_t>(count));
            if (tb.cqd_.isRecordingPicture()) {
                const auto& st = tb.qd_.state();
                tb.cqd_.picRecordText(st.txFont, st.txSize, st.txFace, st.txMode, st.penLoc, s);
                tb.qd_.move(static_cast<int16_t>(tb.qd_.stringWidth(s)), 0);
                return;
            }
            tb.qd_.drawString(s);
        }
    });
    reg("CharWidth", [](PPCToolbox& tb) {
        const auto& st = tb.qd_.state();
        tb.retI16(static_cast<int16_t>(QuickDraw::styledCharWidth(st.txFont, static_cast<uint8_t>(tb.argU32(0)), st.txFace)));
    });
    reg("StringWidth", [](PPCToolbox& tb) {
        uint32_t sPtr = tb.argU32(0);
        if (sPtr && tb.cqd_.customPortProc(tb.currentPort_, ColorQD::QDProcSlot::TxMeas)) {
            uint8_t len = tb.mem_.read8(sPtr);
            uint32_t a[5] = {len, sPtr + 1u, 0u, 0u, 0u}, ret = 0u;
            if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::TxMeas, a, 5, ret)) {
                tb.retI16(static_cast<int16_t>(ret & 0xFFFFu));
                return;
            }
        }
        const auto& st = tb.qd_.state();
        tb.retI16(static_cast<int16_t>(QuickDraw::styledStringWidth(st.txFont, tb.mem_.readPString(sPtr), st.txFace)));
    });
    reg("TextWidth", [](PPCToolbox& tb) {
        uint32_t buf = tb.argU32(0); int16_t first = tb.argI16(1), count = tb.argI16(2);
        if (!buf || count <= 0) { tb.retI16(0); return; }
        if (tb.cqd_.customPortProc(tb.currentPort_, ColorQD::QDProcSlot::TxMeas)) {
            uint32_t a[5] = {static_cast<uint16_t>(count), buf + static_cast<uint32_t>(first), 0u, 0u, 0u}, ret = 0u;
            if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::TxMeas, a, 5, ret)) {
                tb.retI16(static_cast<int16_t>(ret & 0xFFFFu));
                return;
            }
        }
        std::string s(static_cast<size_t>(count), '\0');
        tb.mem_.readBytes(buf + static_cast<uint32_t>(first), &s[0], static_cast<uint32_t>(count));
        const auto& st = tb.qd_.state();
        tb.retI16(static_cast<int16_t>(QuickDraw::styledStringWidth(st.txFont, s, st.txFace)));
    });
    reg("GetFontInfo", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        if (p) {
            const auto& st = tb.qd_.state();
            int16_t asc  = static_cast<int16_t>(BitmapFonts::fontAscent(st.txFont));
            int16_t desc = static_cast<int16_t>(BitmapFonts::fontDescent(st.txFont));
            int16_t widMax = static_cast<int16_t>(QuickDraw::styledCharWidth(st.txFont, 'W', st.txFace));
            tb.mem_.write16(p + 0u, static_cast<uint16_t>(asc));
            tb.mem_.write16(p + 2u, static_cast<uint16_t>(desc));
            tb.mem_.write16(p + 4u, static_cast<uint16_t>(widMax));
            tb.mem_.write16(p + 6u, 2u);
        }
    });

    // Color, Blit, PICT, Cursors, GWorlds, GDevices, Palettes
    reg("RGBForeColor", [](PPCToolbox& tb) {
        MacRGB16 rgb = readMacRGB(tb.mem_, tb.argU32(0));
        tb.cqd_.setRGBForeColor(tb.currentPort_, rgb);
        if (tb.cqd_.isRecordingPicture()) tb.cqd_.picRecordRGBForeColor(rgb);
    });
    reg("RGBBackColor", [](PPCToolbox& tb) {
        MacRGB16 rgb = readMacRGB(tb.mem_, tb.argU32(0));
        tb.cqd_.setRGBBackColor(tb.currentPort_, rgb);
        if (tb.cqd_.isRecordingPicture()) tb.cqd_.picRecordRGBBackColor(rgb);
    });
    reg("GetForeColor", [](PPCToolbox& tb) { writeMacRGB(tb.mem_, tb.argU32(0), tb.cqd_.getRGBForeColor(tb.currentPort_)); });
    reg("GetBackColor", [](PPCToolbox& tb) { writeMacRGB(tb.mem_, tb.argU32(0), tb.cqd_.getRGBBackColor(tb.currentPort_)); });
    reg("ForeColor",    [](PPCToolbox& tb) {
        tb.cqd_.setOldForeColor(tb.currentPort_, tb.argI32(0));
        if (tb.cqd_.isRecordingPicture()) tb.cqd_.picRecordRGBForeColor(tb.cqd_.getRGBForeColor(tb.currentPort_));
    });
    reg("BackColor",    [](PPCToolbox& tb) {
        tb.cqd_.setOldBackColor(tb.currentPort_, tb.argI32(0));
        if (tb.cqd_.isRecordingPicture()) tb.cqd_.picRecordRGBBackColor(tb.cqd_.getRGBBackColor(tb.currentPort_));
    });
    reg("OpColor",      [](PPCToolbox& tb) { tb.cqd_.setOpColor(tb.currentPort_, readMacRGB(tb.mem_, tb.argU32(0))); });
    reg("SetCPixel", [](PPCToolbox& tb) {
        MacRGB16 rgb = readMacRGB(tb.mem_, tb.argU32(2));
        uint8_t idx = static_cast<uint8_t>(tb.cqd_.color2Index(rgb));
        tb.qd_.setCPixelLocal(tb.argI16(0), tb.argI16(1),
                              {static_cast<uint8_t>(rgb.r >> 8), static_cast<uint8_t>(rgb.g >> 8), static_cast<uint8_t>(rgb.b >> 8)}, idx);
    });
    reg("GetCPixel", [](PPCToolbox& tb) {
        RGBColor c = tb.qd_.getCPixelLocal(tb.argI16(0), tb.argI16(1));
        writeMacRGB(tb.mem_, tb.argU32(2), {static_cast<uint16_t>(c.r * 257), static_cast<uint16_t>(c.g * 257), static_cast<uint16_t>(c.b * 257)});
    });
    reg("CopyBits", [](PPCToolbox& tb) {
        uint32_t srcB = tb.argU32(0), dstB = tb.argU32(1), srcRP = tb.argU32(2), dstRP = tb.argU32(3);
        int16_t mode = tb.argI16(4); uint32_t mRgn = tb.argU32(5);
        if (tb.cqd_.customPortProc(tb.currentPort_, ColorQD::QDProcSlot::Bits)) {
            uint32_t a[5] = {srcB, srcRP, dstRP, static_cast<uint16_t>(mode), mRgn}, ret = 0u;
            if (tb.cqd_.dispatchBottleneck(tb.currentPort_, ColorQD::QDProcSlot::Bits, a, 5, ret)) return;
        }
        MacRect sr = tb.mem_.readRect(srcRP), dr = tb.mem_.readRect(dstRP);
        if (tb.cqd_.isRecordingPicture()) {
            tb.cqd_.picRecordCopyBits(tb.currentPort_, srcB, sr, dr, mode);
            return;
        }
        tb.cqd_.copyBits(tb.currentPort_, srcB, dstB, sr, dr, mode, mRgn);
    });
    reg("CopyMask", [](PPCToolbox& tb) {
        tb.cqd_.copyMask(tb.currentPort_, tb.argU32(0), tb.argU32(1), tb.argU32(2),
                         tb.mem_.readRect(tb.argU32(3)), tb.mem_.readRect(tb.argU32(4)),
                         tb.mem_.readRect(tb.argU32(5)), srcCopy, 0u);
    });
    reg("CopyDeepMask", [](PPCToolbox& tb) {
        tb.cqd_.copyMask(tb.currentPort_, tb.argU32(0), tb.argU32(1), tb.argU32(2),
                         tb.mem_.readRect(tb.argU32(3)), tb.mem_.readRect(tb.argU32(4)),
                         tb.mem_.readRect(tb.argU32(5)), tb.argI16(6), tb.argU32(7));
    });
    reg("ScrollRect", [](PPCToolbox& tb) {
        tb.cqd_.scrollRect(tb.currentPort_, tb.mem_.readRect(tb.argU32(0)),
                           tb.argI16(1), tb.argI16(2), tb.argU32(3));
    });
    reg("SeedCFill", [](PPCToolbox& tb) {
        uint32_t srcB = tb.argU32(0), dstB = tb.argU32(1);
        MacRect srcR = tb.mem_.readRect(tb.argU32(2));
        MacRect dstR = tb.mem_.readRect(tb.argU32(3));
        int16_t seedH = tb.argI16(4), seedV = tb.argI16(5);
        uint32_t matchUPP = tb.argU32(6);
        ColorQD::ColorMatchFn fn;
        uint32_t matchTVec = tb.resolveUPPToTVector(matchUPP);
        if (matchTVec) {
            uint32_t tmpBuf = tb.mem_.newPtr(16u, true);
            fn = [&tb, matchTVec, tmpBuf](MacRGB16 rgb, uint32_t& outPos) -> bool {
                writeMacRGB(tb.mem_, tmpBuf, rgb);
                tb.mem_.write32(tmpBuf + 8u, 0u);
                uint32_t cbArgs[2] = {tmpBuf, tmpBuf + 8u};
                uint32_t r = tb.cpu_.callTVector(matchTVec, cbArgs, 2u);
                outPos = tb.mem_.read32(tmpBuf + 8u);
                return (r & 0xFFu) != 0u;
            };
            tb.cqd_.seedCFill(srcB, dstB, srcR, dstR, seedH, seedV, fn);
            tb.mem_.disposePtr(tmpBuf);
        } else {
            tb.cqd_.seedCFill(srcB, dstB, srcR, dstR, seedH, seedV);
        }
    });
    reg("CalcCMask", [](PPCToolbox& tb) {
        uint32_t srcB = tb.argU32(0), dstB = tb.argU32(1);
        MacRect srcR = tb.mem_.readRect(tb.argU32(2));
        MacRect dstR = tb.mem_.readRect(tb.argU32(3));
        uint32_t seedRgbPtr = tb.argU32(4);
        MacRGB16 seedRgb{};
        const MacRGB16* seedRgbArg = nullptr;
        if (seedRgbPtr) { seedRgb = readMacRGB(tb.mem_, seedRgbPtr); seedRgbArg = &seedRgb; }
        uint32_t matchUPP = tb.argU32(5);
        uint32_t matchTVec = tb.resolveUPPToTVector(matchUPP);
        if (matchTVec) {
            uint32_t tmpBuf = tb.mem_.newPtr(16u, true);
            ColorQD::ColorMatchFn fn = [&tb, matchTVec, tmpBuf](MacRGB16 rgb, uint32_t& outPos) -> bool {
                writeMacRGB(tb.mem_, tmpBuf, rgb);
                tb.mem_.write32(tmpBuf + 8u, 1u);
                uint32_t cbArgs[2] = {tmpBuf, tmpBuf + 8u};
                uint32_t r = tb.cpu_.callTVector(matchTVec, cbArgs, 2u);
                outPos = tb.mem_.read32(tmpBuf + 8u);
                return (r & 0xFFu) != 0u;
            };
            tb.cqd_.calcCMask(srcB, dstB, srcR, dstR, seedRgbArg, fn);
            tb.mem_.disposePtr(tmpBuf);
        } else {
            tb.cqd_.calcCMask(srcB, dstB, srcR, dstR, seedRgbArg);
        }
    });
    reg("SeedFill", [](PPCToolbox& tb) {
        tb.cqd_.seedFill(tb.argU32(0), tb.argU32(1), tb.argI16(2), tb.argI16(3),
                         tb.argI16(4), tb.argI16(5), tb.argI16(6), tb.argI16(7));
    });
    reg("CalcMask", [](PPCToolbox& tb) {
        tb.cqd_.calcMask(tb.argU32(0), tb.argU32(1), tb.argI16(2), tb.argI16(3),
                         tb.argI16(4), tb.argI16(5));
    });
    reg("DrawPicture", [](PPCToolbox& tb) {
        PictDecoder::drawPicture(tb.mem_, tb.qd_, tb.cqd_, tb.currentPort_, tb.argU32(0), tb.mem_.readRect(tb.argU32(1)));
    });
    reg("GetPicture", [](PPCToolbox& tb) {
        tb.retU32(tb.vfs_.loadResourceHandle(tb.mem_, fourCC("PICT"), tb.argI16(0), false, tb.resLoadEnabled_));
    });
    reg("GetCIcon", [](PPCToolbox& tb) {
        tb.retU32(tb.vfs_.loadResourceHandle(tb.mem_, fourCC("cicn"), tb.argI16(0), false, tb.resLoadEnabled_));
    });
    reg("PlotCIcon", [](PPCToolbox& tb) {
        tb.cqd_.plotCIcon(tb.currentPort_, tb.mem_.readRect(tb.argU32(0)), tb.argU32(1));
    });
    reg("DisposeCIcon", [](PPCToolbox& tb) { tb.mem_.disposeHandle(tb.argU32(0)); });
    reg("GetIcon", [](PPCToolbox& tb) {
        tb.sysResErrClear_ = false;
        int16_t id = tb.argI16(0);
        uint32_t h = tb.vfs_.loadResourceHandle(tb.mem_, fourCC("ICON"), id, false, tb.resLoadEnabled_);
        if (!h) h = tb.loadSystemFallbackResource(fourCC("ICON"), id);
        tb.retU32(h);
    });
    reg("PlotIcon", [](PPCToolbox& tb) {
        MacRect r = tb.mem_.readRect(tb.argU32(0));
        uint32_t h = tb.argU32(1);
        if (h && tb.mem_.getHandleSize(h) >= 128u) {
            uint8_t bits[128];
            tb.mem_.readBytes(tb.mem_.derefHandle(h), bits, 128u);
            tb.qd_.drawBitmap1Bit(bits, 4, 32, 32, r.left, r.top, srcCopy);
        }
    });
    reg("OpenPicture", [](PPCToolbox& tb) {
        uint32_t h = tb.cqd_.openPicture(tb.mem_.readRect(tb.argU32(0)));
        if (tb.currentPort_) tb.cqd_.syncPortFromQuickDraw(tb.currentPort_);
        tb.retU32(h);
    });
    reg("OpenCPicture", [](PPCToolbox& tb) {
        uint32_t h = tb.cqd_.openCPicture(tb.argU32(0));
        if (tb.currentPort_) tb.cqd_.syncPortFromQuickDraw(tb.currentPort_);
        tb.retU32(h);
    });
    reg("ClosePicture", [](PPCToolbox& tb) {
        tb.cqd_.closePicture();
        if (tb.currentPort_) tb.cqd_.syncPortFromQuickDraw(tb.currentPort_);
    });
    reg("KillPicture",  [](PPCToolbox& tb) { tb.mem_.disposeHandle(tb.argU32(0)); });
    reg("NewPixMap",    [](PPCToolbox& tb) { tb.retU32(tb.cqd_.newPixMap()); });
    reg("DisposePixMap",[](PPCToolbox& tb) { tb.cqd_.disposePixMap(tb.argU32(0)); });
    reg("NewPixPat",    [](PPCToolbox& tb) { tb.retU32(tb.cqd_.newPixPat()); });
    reg("DisposePixPat",[](PPCToolbox& tb) { tb.cqd_.disposePixPat(tb.argU32(0)); });
    reg("MakeRGBPat",   [](PPCToolbox& tb) { tb.cqd_.makeRGBPat(tb.argU32(0), readMacRGB(tb.mem_, tb.argU32(1))); });
    reg("SetDeviceAttribute", [](PPCToolbox& tb) { tb.cqd_.setDeviceAttribute(tb.argU32(0), tb.argI16(1), tb.argBool(2)); });
    reg("DisposeGDevice",     [](PPCToolbox& tb) { tb.cqd_.disposeGDevice(tb.argU32(0)); });
    reg("InitCursor", [](PPCToolbox& tb) { tb.hasCustomCursor_ = false; tb.hasColorCursor_ = false; tb.cursorHidden_ = false; tb.cursorHideLevel_ = 0; });
    reg("HideCursor", [](PPCToolbox& tb) { ++tb.cursorHideLevel_; tb.cursorHidden_ = true; });
    reg("ShowCursor", [](PPCToolbox& tb) { if (tb.cursorHideLevel_ > 0) --tb.cursorHideLevel_; tb.cursorHidden_ = (tb.cursorHideLevel_ > 0); });
    reg("ObscureCursor", [](PPCToolbox&) {});
    reg("ShieldCursor",  [](PPCToolbox&) {});
    reg("SetCursor", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        if (!p) return;
        for (int i = 0; i < 16; ++i) tb.customCursor_.data[i] = tb.mem_.read16(p + i * 2u);
        for (int i = 0; i < 16; ++i) tb.customCursor_.mask[i] = tb.mem_.read16(p + 32u + i * 2u);
        tb.customCursor_.hotV = static_cast<int16_t>(tb.mem_.read16(p + 64u));
        tb.customCursor_.hotH = static_cast<int16_t>(tb.mem_.read16(p + 66u));
        tb.hasCustomCursor_ = true;
        tb.hasColorCursor_  = false;
    });
    reg("GetCCursor", [](PPCToolbox& tb) {
        tb.sysResErrClear_ = false;
        int16_t id = tb.argI16(0);
        uint32_t h = tb.vfs_.loadResourceHandle(tb.mem_, fourCC("crsr"), id, false, tb.resLoadEnabled_);
        tb.retU32(h);
    });
    reg("SetCCursor", [](PPCToolbox& tb) {
        uint32_t ccH = tb.argU32(0);
        if (!ccH) { tb.hasColorCursor_ = false; return; }
        uint32_t p = tb.mem_.derefHandle(ccH);
        uint32_t sz = tb.mem_.getHandleSize(ccH);
        if (!p || sz < 96u) return;
        for (int r = 0; r < 16; ++r) {
            tb.customCursor_.data[r] = tb.mem_.read16(p + 20u + static_cast<uint32_t>(r * 2));
            tb.customCursor_.mask[r] = tb.mem_.read16(p + 52u + static_cast<uint32_t>(r * 2));
        }
        tb.customCursor_.hotV = static_cast<int16_t>(tb.mem_.read16(p + 84u));
        tb.customCursor_.hotH = static_cast<int16_t>(tb.mem_.read16(p + 86u));
        tb.hasCustomCursor_ = true;
        tb.colorCursor_.hotV = tb.customCursor_.hotV;
        tb.colorCursor_.hotH = tb.customCursor_.hotH;
        tb.colorCursor_.rgba.fill(0u);

        uint32_t pmOff  = tb.mem_.read32(p + 2u);
        uint32_t datOff = tb.mem_.read32(p + 6u);
        uint32_t pmAddr = (pmOff < sz && pmOff + 50u <= sz) ? (p + pmOff) : tb.mem_.derefHandle(pmOff);
        uint32_t datAddr = (datOff < sz) ? (p + datOff) : tb.mem_.derefHandle(datOff);
        if (pmAddr && datAddr) {
            int rb = static_cast<int>(tb.mem_.read16(pmAddr + 4u) & 0x3FFFu);
            int pSize = static_cast<int>(tb.mem_.read16(pmAddr + 32u));
            uint32_t ctOff = tb.mem_.read32(pmAddr + 42u);
            uint32_t ctAddr = (ctOff < sz && ctOff + 8u <= sz) ? (p + ctOff) : tb.mem_.derefHandle(ctOff);
            std::array<uint32_t, 256> pal{};
            for (int i = 0; i < 256; ++i) pal[i] = 0xFF000000u;
            if (ctAddr) {
                int ctSize = static_cast<int>(tb.mem_.read16(ctAddr + 6u));
                for (int i = 0; i <= std::min(ctSize, 255); ++i) {
                    uint32_t e = ctAddr + 8u + static_cast<uint32_t>(i * 8);
                    uint16_t idx = tb.mem_.read16(e + 0u) & 0xFFu;
                    uint8_t cr = static_cast<uint8_t>(tb.mem_.read16(e + 2u) >> 8);
                    uint8_t cg = static_cast<uint8_t>(tb.mem_.read16(e + 4u) >> 8);
                    uint8_t cb = static_cast<uint8_t>(tb.mem_.read16(e + 6u) >> 8);
                    pal[idx] = 0xFF000000u | (static_cast<uint32_t>(cr) << 16) |
                               (static_cast<uint32_t>(cg) << 8) | cb;
                }
            }
            bool anyColor = false;
            if (rb > 0 && (pSize == 1 || pSize == 2 || pSize == 4 || pSize == 8)) {
                int ppb = 8 / pSize;
                uint32_t pmask = (1u << pSize) - 1u;
                for (int y = 0; y < 16; ++y) {
                    uint16_t mRow = tb.customCursor_.mask[y];
                    uint16_t dRow = tb.customCursor_.data[y];
                    for (int x = 0; x < 16; ++x) {
                        uint16_t bit = static_cast<uint16_t>(0x8000u >> x);
                        if (((mRow | dRow) & bit) == 0u) continue;
                        uint8_t b = tb.mem_.read8(datAddr + static_cast<uint32_t>(y * rb + x / ppb));
                        int shift = (ppb - 1 - (x % ppb)) * pSize;
                        uint8_t idx = static_cast<uint8_t>((b >> shift) & pmask);
                        tb.colorCursor_.rgba[static_cast<size_t>(y * 16 + x)] = pal[idx];
                        anyColor = true;
                    }
                }
            }
            tb.hasColorCursor_ = anyColor;
        } else {
            tb.hasColorCursor_ = false;
        }
    });
    reg("DisposeCCursor", [](PPCToolbox& tb) { tb.mem_.disposeHandle(tb.argU32(0)); });
    reg("DisposCCursor", handlerTable_["DisposeCCursor"]);
    reg("GetCursor", [](PPCToolbox& tb) {
        tb.sysResErrClear_ = false;
        int16_t id = tb.argI16(0);
        uint32_t h = tb.vfs_.loadResourceHandle(tb.mem_, fourCC("CURS"), id, false, tb.resLoadEnabled_);
        if (!h) h = tb.loadSystemFallbackResource(fourCC("CURS"), id);
        tb.retU32(h);
    });
    reg("GetPattern", [](PPCToolbox& tb) {
        tb.sysResErrClear_ = false;
        int16_t id = tb.argI16(0);
        uint32_t h = tb.vfs_.loadResourceHandle(tb.mem_, fourCC("PAT "), id, false, tb.resLoadEnabled_);
        if (!h) h = tb.loadSystemFallbackResource(fourCC("PAT "), id);
        tb.retU32(h);
    });
    reg("GetPat", handlerTable_["GetPattern"]);
    reg("GetIndPattern", [](PPCToolbox& tb) {
        uint32_t dstPat = tb.argU32(0);
        int16_t patListID = tb.argI16(1), index = tb.argI16(2);
        if (!dstPat) return;
        uint32_t h = tb.vfs_.loadResourceHandle(tb.mem_, fourCC("PAT#"), patListID, false, true);
        if (!h) h = tb.loadSystemFallbackResource(fourCC("PAT#"), patListID);
        if (h) {
            uint32_t p = tb.mem_.derefHandle(h);
            uint32_t sz = tb.mem_.getHandleSize(h);
            if (p && sz >= 2u) {
                int count = tb.mem_.read16(p);
                if (index >= 1 && index <= count && static_cast<uint32_t>(2 + (index - 1) * 8 + 8) <= sz) {
                    tb.mem_.blockMove(p + 2u + static_cast<uint32_t>((index - 1) * 8), dstPat, 8u);
                    return;
                }
            }
        }
        const Pattern& fallback = QuickDraw::pattern(std::max<int>(0, index - 1) % 24);
        tb.mem_.writeBytes(dstPat, fallback.data(), 8u);
    });

    // GWorld / Offscreen
    reg("NewGWorld", [](PPCToolbox& tb) {
        uint32_t outGwPtr = tb.argU32(0);
        int16_t  depth    = tb.argI16(1);
        MacRect  bounds   = tb.mem_.readRect(tb.argU32(2));
        uint32_t cTabH    = tb.argU32(3);
        if (depth <= 0) depth = tb.mem_.indexedColorMode() ? 8 : 8;
        int w = std::max(1, bounds.width());
        int h = std::max(1, bounds.height());
        int rowBytes = ((w * depth + 31) / 32) * 4;
        uint32_t pixBuf = tb.mem_.newPtr(static_cast<uint32_t>(rowBytes * h), true);
        uint32_t pmH    = tb.cqd_.newPixMap();
        uint32_t gwPtr  = tb.mem_.newPtr(108u, true);
        if (!pixBuf || !pmH || !gwPtr) { tb.retI16(-108); return; }
        uint32_t pm = tb.mem_.derefHandle(pmH);
        tb.mem_.write32(pm + 0u,  pixBuf);
        tb.mem_.write16(pm + 4u,  static_cast<uint16_t>(0x8000u | (rowBytes & 0x3FFFu)));
        tb.mem_.writeRect(pm + 6u, bounds);
        tb.mem_.write16(pm + 30u, (depth >= 16) ? 16u : 0u);
        tb.mem_.write16(pm + 32u, static_cast<uint16_t>(depth));
        tb.mem_.write16(pm + 34u, (depth >= 16) ? 3u : 1u);
        tb.mem_.write16(pm + 36u, (depth == 32) ? 8u : ((depth == 16) ? 5u : static_cast<uint16_t>(depth)));
        tb.mem_.write32(pm + 42u, cTabH ? cTabH : tb.cqd_.mainClut());
        tb.cqd_.initCGrafPort(gwPtr, bounds, bounds, pmH);
        if (outGwPtr) tb.mem_.write32(outGwPtr, gwPtr);
        tb.retI16(0);
    });
    reg("UpdateGWorld", [](PPCToolbox& tb) { tb.retI32(0); });
    reg("DisposeGWorld", [](PPCToolbox& tb) {
        uint32_t gw = tb.argU32(0);
        if (!gw) return;
        uint32_t pmH = tb.mem_.read32(gw + 2u);
        if (pmH) {
            uint32_t pm = tb.mem_.derefHandle(pmH);
            if (pm) {
                uint32_t base = tb.mem_.read32(pm);
                if (base && base != tb.mem_.activeScreenBase()) tb.mem_.disposePtr(base);
            }
            tb.cqd_.disposePixMap(pmH);
        }
        tb.mem_.disposePtr(gw);
    });
    reg("GetGWorld", [](PPCToolbox& tb) {
        if (tb.argU32(0)) tb.mem_.write32(tb.argU32(0), tb.currentPort_);
        if (tb.argU32(1)) tb.mem_.write32(tb.argU32(1), tb.cqd_.currentGDevice());
    });
    reg("SetGWorld", [](PPCToolbox& tb) {
        uint32_t port = tb.argU32(0), gdh = tb.argU32(1);
        if (port) { tb.currentPort_ = port; tb.cqd_.syncQuickDrawFromPort(port); }
        if (gdh)  tb.cqd_.setGDevice(gdh);
    });
    reg("GetGWorldPixMap", [](PPCToolbox& tb) {
        uint32_t gw = tb.argU32(0);
        tb.retU32(gw ? tb.mem_.read32(gw + 2u) : 0u);
    });
    reg("LockPixels",       [](PPCToolbox& tb) { tb.retBool(tb.argU32(0) != 0u); });
    reg("UnlockPixels",     [](PPCToolbox&) {});
    reg("AllowPurgePixels", [](PPCToolbox&) {});
    reg("NoPurgePixels",    [](PPCToolbox&) {});
    reg("GetPixelsState",   [](PPCToolbox& tb) { tb.retU32(0x80u); });
    reg("SetPixelsState",   [](PPCToolbox&) {});
    reg("GetPixBaseAddr",   [](PPCToolbox& tb) {
        uint32_t pm = tb.mem_.derefHandle(tb.argU32(0));
        tb.retU32(pm ? tb.mem_.read32(pm) : 0u);
    });
    reg("GetPixRowBytes",   [](PPCToolbox& tb) {
        uint32_t pm = tb.mem_.derefHandle(tb.argU32(0));
        tb.retU32(pm ? (tb.mem_.read16(pm + 4u) & 0x3FFFu) : 0u);
    });
    reg("GetGWorldDevice",  [](PPCToolbox& tb) { tb.retU32(tb.cqd_.mainGDevice()); });

    // GDevice / Color Manager / Palette Manager
    reg("GetMainDevice",  [](PPCToolbox& tb) { tb.retU32(tb.cqd_.mainGDevice()); });
    reg("GetDeviceList",  [](PPCToolbox& tb) { tb.retU32(tb.cqd_.mainGDevice()); });
    reg("GetNextDevice",  [](PPCToolbox& tb) { tb.retU32(0u); });
    reg("GetGDevice",     [](PPCToolbox& tb) { tb.retU32(tb.cqd_.currentGDevice()); });
    reg("SetGDevice",     [](PPCToolbox& tb) { tb.cqd_.setGDevice(tb.argU32(0)); });
    reg("GetMaxDevice",   [](PPCToolbox& tb) { tb.retU32(tb.cqd_.mainGDevice()); });
    reg("TestDeviceAttribute", [](PPCToolbox& tb) { tb.retBool(tb.cqd_.testDeviceAttribute(tb.argU32(0), tb.argI16(1))); });
    reg("HasDepth",       [](PPCToolbox& tb) { tb.retI16(tb.cqd_.hasDepth(tb.argU32(0), tb.argI16(1), tb.argI16(2), tb.argI16(3))); });
    reg("SetDepth",       [](PPCToolbox& tb) { tb.retI16(tb.cqd_.setDepth(tb.argU32(0), tb.argI16(1), tb.argI16(2), tb.argI16(3))); });
    reg("GetCTable",      [](PPCToolbox& tb) { tb.retU32(tb.cqd_.getCTable(tb.argI16(0))); });
    reg("DisposeCTable",  [](PPCToolbox& tb) { tb.cqd_.disposeCTable(tb.argU32(0)); });
    reg("Color2Index",    [](PPCToolbox& tb) { tb.retU32(tb.cqd_.color2Index(readMacRGB(tb.mem_, tb.argU32(0)))); });
    reg("Index2Color",    [](PPCToolbox& tb) { writeMacRGB(tb.mem_, tb.argU32(1), tb.cqd_.index2Color(tb.argU32(0))); });
    reg("MakeITable",     [](PPCToolbox& tb) { tb.cqd_.makeITable(tb.argU32(0), tb.argU32(1), tb.argI16(2)); });
    reg("SetEntries",     [](PPCToolbox& tb) { tb.cqd_.setEntries(tb.argI16(0), tb.argI16(1), tb.argU32(2)); });
    reg("QDError",        [](PPCToolbox& tb) { tb.retI16(tb.cqd_.qdError()); });
    reg("InitPalettes",   [](PPCToolbox& tb) { tb.cqd_.initPalettes(); });
    reg("NewPalette",     [](PPCToolbox& tb) { tb.retU32(tb.cqd_.newPalette(tb.argI16(0), tb.argU32(1), tb.argI16(2), tb.argI16(3))); });
    reg("GetNewPalette",  [](PPCToolbox& tb) { tb.retU32(tb.cqd_.getNewPalette(tb.argI16(0))); });
    reg("DisposePalette", [](PPCToolbox& tb) { tb.cqd_.disposePalette(tb.argU32(0)); });
    reg("SetPalette",     [](PPCToolbox& tb) { tb.cqd_.setPalette(tb.argU32(0), tb.argU32(1), tb.argBool(2)); });
    reg("NSetPalette",    [](PPCToolbox& tb) { tb.cqd_.nSetPalette(tb.argU32(0), tb.argU32(1), tb.argI16(2)); });
    reg("GetPalette",     [](PPCToolbox& tb) { tb.retU32(tb.cqd_.getPalette(tb.argU32(0))); });
    reg("ActivatePalette",[](PPCToolbox& tb) { tb.cqd_.activatePalette(tb.argU32(0)); });
    reg("PmForeColor",    [](PPCToolbox& tb) { tb.cqd_.pmForeColor(tb.currentPort_, tb.argI16(0)); });
    reg("PmBackColor",    [](PPCToolbox& tb) { tb.cqd_.pmBackColor(tb.currentPort_, tb.argI16(0)); });
    reg("GetEntryColor",  [](PPCToolbox& tb) { writeMacRGB(tb.mem_, tb.argU32(2), tb.cqd_.getEntryColor(tb.argU32(0), tb.argI16(1))); });
    reg("SetEntryColor",  [](PPCToolbox& tb) { tb.cqd_.setEntryColor(tb.argU32(0), tb.argI16(1), readMacRGB(tb.mem_, tb.argU32(2))); });
    reg("CTab2Palette",   [](PPCToolbox& tb) { tb.cqd_.cTab2Palette(tb.argU32(0), tb.argU32(1), tb.argI16(2), tb.argI16(3)); });
    reg("Palette2CTab",   [](PPCToolbox& tb) { tb.cqd_.palette2CTab(tb.argU32(0), tb.argU32(1)); });
    reg("SaveFore",       [](PPCToolbox& tb) { tb.cqd_.saveFore(tb.currentPort_, tb.argU32(0)); });
    reg("RestoreFore",    [](PPCToolbox& tb) { tb.cqd_.restoreFore(tb.currentPort_, tb.argU32(0)); });
    reg("SaveBack",       [](PPCToolbox& tb) { tb.cqd_.saveBack(tb.currentPort_, tb.argU32(0)); });
    reg("RestoreBack",    [](PPCToolbox& tb) { tb.cqd_.restoreBack(tb.currentPort_, tb.argU32(0)); });
    // Palette Manager animation, usage, sizing and device queries (PaletteDispatch parity with 68k)
    reg("AnimateEntry",   [](PPCToolbox& tb) {
        tb.cqd_.animateEntry(tb.argU32(0), tb.argI16(1), readMacRGB(tb.mem_, tb.argU32(2)));
        tb.mem_.markDisplayDirty();
        if (tb.mem_.indexedColorMode()) tb.mem_.markVramDirty();
    });
    reg("AnimatePalette", [](PPCToolbox& tb) {
        tb.cqd_.animatePalette(tb.argU32(0), tb.argU32(1), tb.argI16(2), tb.argI16(3), tb.argI16(4));
        tb.mem_.markDisplayDirty();
        if (tb.mem_.indexedColorMode()) tb.mem_.markVramDirty();
    });
    reg("GetEntryUsage",  [](PPCToolbox& tb) {
        int16_t usage = 0, tol = 0;
        tb.cqd_.getEntryUsage(tb.argU32(0), tb.argI16(1), usage, tol);
        if (uint32_t p = tb.argU32(2)) tb.mem_.write16(p, static_cast<uint16_t>(usage));
        if (uint32_t p = tb.argU32(3)) tb.mem_.write16(p, static_cast<uint16_t>(tol));
    });
    reg("SetEntryUsage",  [](PPCToolbox& tb) { tb.cqd_.setEntryUsage(tb.argU32(0), tb.argI16(1), tb.argI16(2), tb.argI16(3)); });
    reg("CopyPalette",    [](PPCToolbox& tb) {
        tb.cqd_.copyPalette(tb.argU32(0), tb.argU32(1), tb.argI16(2), tb.argI16(3), tb.argI16(4));
    });
    reg("Entry2Index",    [](PPCToolbox& tb) {
        int16_t entry = tb.argI16(0);
        uint32_t pal = tb.cqd_.getPalette(tb.currentPort_);
        tb.retU32(pal ? tb.cqd_.color2Index(tb.cqd_.getEntryColor(pal, entry))
                      : static_cast<uint32_t>(std::max<int16_t>(0, entry)));
    });
    reg("ResizePalette",  [](PPCToolbox& tb) {
        uint32_t pal = tb.argU32(0);
        int16_t size = tb.argI16(1);
        if (!pal || size < 0 || size > 4096) return;
        uint32_t pp = tb.mem_.derefHandle(pal);
        int16_t old = pp ? static_cast<int16_t>(tb.mem_.read16(pp)) : 0;
        if (pp && tb.mem_.setHandleSize(pal, 16u + 16u * static_cast<uint32_t>(size))) {
            pp = tb.mem_.derefHandle(pal);
            for (int i = std::max<int>(0, old); i < size; ++i) tb.mem_.zeroBytes(pp + 16u + 16u * static_cast<uint32_t>(i), 16u);
            tb.mem_.write16(pp, static_cast<uint16_t>(size));
        }
    });
    reg("SetPaletteUpdates", [](PPCToolbox& tb) { if (uint32_t p = tb.argU32(0)) tb.paletteUpdates_[p] = tb.argI16(1); });
    reg("GetPaletteUpdates", [](PPCToolbox& tb) {
        auto it = tb.paletteUpdates_.find(tb.argU32(0));
        tb.retI16(it != tb.paletteUpdates_.end() ? it->second : static_cast<int16_t>(0xE000)); // pmAllUpdates
    });
    reg("PMgrVersion",       [](PPCToolbox& tb) { tb.retI16(0x0202); });
    reg("RestoreDeviceClut", [](PPCToolbox& tb) { tb.cqd_.restoreDeviceClut(tb.argU32(0)); });
    // GetGray(device, const RGBColor* backGround, RGBColor* foreGround) -> Boolean
    reg("GetGray", [](PPCToolbox& tb) {
        uint32_t gdH = tb.argU32(0), backP = tb.argU32(1), foreP = tb.argU32(2);
        if (!gdH) gdH = tb.cqd_.mainGDevice();
        int depth = tb.qd_.colorMode() ? 8 : 1;
        if (uint32_t gd = gdH ? tb.mem_.derefHandle(gdH) : 0u) {
            if (uint32_t pm = tb.mem_.derefHandle(tb.mem_.read32(gd + 22u))) {
                int ps = static_cast<int16_t>(tb.mem_.read16(pm + 32u));
                if (ps > 0 && ps <= 32) depth = ps;
            }
        }
        if (!foreP || !backP) { tb.retBool(false); return; }
        MacRGB16 b = readMacRGB(tb.mem_, backP), f = readMacRGB(tb.mem_, foreP);
        MacRGB16 mid{static_cast<uint16_t>((b.r + f.r) / 2), static_cast<uint16_t>((b.g + f.g) / 2),
                     static_cast<uint16_t>((b.b + f.b) / 2)};
        auto same = [](const MacRGB16& x, const MacRGB16& y) { return x.r == y.r && x.g == y.g && x.b == y.b; };
        auto dist = [](const MacRGB16& x, const MacRGB16& y) {
            double dr = double(x.r) - y.r, dg = double(x.g) - y.g, db = double(x.b) - y.b;
            return dr * dr + dg * dg + db * db;
        };
        if (depth >= 16) { // direct devices can always show the exact midpoint
            writeMacRGB(tb.mem_, foreP, mid);
            tb.retBool(!same(mid, b) && !same(mid, f));
            return;
        }
        MacRGB16 got{};
        double best = -1.0;
        int n = depth > 1 ? std::min(256, 1 << std::min(depth, 8)) : 2;
        for (int i = 0; i < n; ++i) {
            MacRGB16 c = depth > 1 ? tb.cqd_.index2Color(static_cast<uint32_t>(i))
                                   : (i ? MacRGB16{0, 0, 0} : MacRGB16{0xFFFF, 0xFFFF, 0xFFFF});
            if (same(c, b) || same(c, f)) continue;
            double d = dist(c, mid);
            if (best < 0 || d < best) { best = d; got = c; }
        }
        bool ok = best >= 0 && best < dist(mid, b) && best < dist(mid, f);
        if (ok) writeMacRGB(tb.mem_, foreP, got);
        tb.retBool(ok);
    });
    reg("Random", [](PPCToolbox& tb) {
        uint32_t seed = tb.mem_.read32(lm::RndSeed);
        if (seed == 0u) seed = 1u;
        seed = static_cast<uint32_t>((uint64_t(seed) * 16807ULL) % 2147483647ULL);
        tb.mem_.write32(lm::RndSeed, seed);
        tb.retI16(static_cast<int16_t>(seed & 0xFFFFu));
    });

    // ---- Window Manager ----
    reg("InitWindows", [](PPCToolbox& tb) { tb.drawAppChrome(); });
    reg("NewWindow", [](PPCToolbox& tb) {
        tb.retU32(tb.createWindowInternal(tb.argU32(0), tb.mem_.readRect(tb.argU32(1)),
                  tb.mem_.readPString(tb.argU32(2)), tb.argBool(3), tb.argI16(4),
                  tb.argBool(6), tb.argU32(7), false));
    });
    reg("NewCWindow", [](PPCToolbox& tb) {
        tb.retU32(tb.createWindowInternal(tb.argU32(0), tb.mem_.readRect(tb.argU32(1)),
                  tb.mem_.readPString(tb.argU32(2)), tb.argBool(3), tb.argI16(4),
                  tb.argBool(6), tb.argU32(7), true));
    });
    auto getNewWinImpl = [](PPCToolbox& tb, bool isColor) {
        int16_t id = tb.argI16(0);
        uint32_t storage = tb.argU32(1);
        MacRect bounds = {48, 40, 320, 480};
        std::string title = tb.appName_;
        bool visible = true, goAway = true;
        int16_t procID = 0;
        uint32_t refCon = 0;
        ResourceFork* rf = tb.vfs_.appResourceFork();
        if (rf) {
            if (const ResourceEntry* e = rf->find(fourCC("WIND"), id); e && e->data.size() >= 18u) {
                const uint8_t* d = e->data.data();
                bounds.top    = static_cast<int16_t>((d[0] << 8) | d[1]);
                bounds.left   = static_cast<int16_t>((d[2] << 8) | d[3]);
                bounds.bottom = static_cast<int16_t>((d[4] << 8) | d[5]);
                bounds.right  = static_cast<int16_t>((d[6] << 8) | d[7]);
                procID  = static_cast<int16_t>((d[8] << 8) | d[9]);
                visible = ((d[10] << 8) | d[11]) != 0;
                goAway  = ((d[12] << 8) | d[13]) != 0;
                refCon  = (uint32_t(d[14]) << 24) | (uint32_t(d[15]) << 16) | (uint32_t(d[16]) << 8) | d[17];
                if (e->data.size() > 18u) {
                    size_t tl = std::min<size_t>(d[18], e->data.size() - 19u);
                    title.assign(reinterpret_cast<const char*>(d + 19), tl);
                }
            }
        }
        tb.retU32(tb.createWindowInternal(storage, bounds, title, visible, procID, goAway, refCon, isColor));
    };
    reg("GetNewWindow",  [](PPCToolbox& tb) {
        int16_t id = tb.argI16(0); uint32_t st = tb.argU32(1);
        MacRect bounds = {48, 40, 320, 480}; std::string title = tb.appName_;
        bool visible = true, goAway = true; int16_t procID = 0; uint32_t refCon = 0;
        if (auto* rf = tb.vfs_.appResourceFork()) {
            if (const auto* e = rf->find(fourCC("WIND"), id); e && e->data.size() >= 18u) {
                const uint8_t* d = e->data.data();
                bounds = {static_cast<int16_t>((d[0]<<8)|d[1]), static_cast<int16_t>((d[2]<<8)|d[3]),
                          static_cast<int16_t>((d[4]<<8)|d[5]), static_cast<int16_t>((d[6]<<8)|d[7])};
                procID = static_cast<int16_t>((d[8]<<8)|d[9]);
                visible = ((d[10]<<8)|d[11]) != 0; goAway = ((d[12]<<8)|d[13]) != 0;
                if (e->data.size() > 18u) title.assign(reinterpret_cast<const char*>(d + 19), std::min<size_t>(d[18], e->data.size() - 19u));
            }
        }
        tb.retU32(tb.createWindowInternal(st, bounds, title, visible, procID, goAway, refCon, false));
    });
    (void)getNewWinImpl;
    reg("GetNewCWindow", [](PPCToolbox& tb) {
        int16_t id = tb.argI16(0); uint32_t st = tb.argU32(1);
        MacRect bounds = {48, 40, 320, 480}; std::string title = tb.appName_;
        bool visible = true, goAway = true; int16_t procID = 0; uint32_t refCon = 0;
        if (auto* rf = tb.vfs_.appResourceFork()) {
            if (const auto* e = rf->find(fourCC("WIND"), id); e && e->data.size() >= 18u) {
                const uint8_t* d = e->data.data();
                bounds = {static_cast<int16_t>((d[0]<<8)|d[1]), static_cast<int16_t>((d[2]<<8)|d[3]),
                          static_cast<int16_t>((d[4]<<8)|d[5]), static_cast<int16_t>((d[6]<<8)|d[7])};
                procID = static_cast<int16_t>((d[8]<<8)|d[9]);
                visible = ((d[10]<<8)|d[11]) != 0; goAway = ((d[12]<<8)|d[13]) != 0;
                if (e->data.size() > 18u) title.assign(reinterpret_cast<const char*>(d + 19), std::min<size_t>(d[18], e->data.size() - 19u));
            }
        }
        tb.retU32(tb.createWindowInternal(st, bounds, title, visible, procID, goAway, refCon, true));
    });
    reg("DisposeWindow", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        tb.windows_.erase(std::remove_if(tb.windows_.begin(), tb.windows_.end(),
            [p](const PPCWindow& w) { return w.ptr == p; }), tb.windows_.end());
        tb.mem_.disposePtr(p);
    });
    reg("CloseWindow", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        tb.windows_.erase(std::remove_if(tb.windows_.begin(), tb.windows_.end(),
            [p](const PPCWindow& w) { return w.ptr == p; }), tb.windows_.end());
    });
    reg("ShowWindow", [](PPCToolbox& tb) {
        if (auto* w = tb.findWindow(tb.argU32(0))) {
            w->visible = true; w->needsUpdate = true;
            tb.drawWindowChrome(*w, true, !w->frameDrawn);
            w->frameDrawn = true;
        }
    });
    reg("HideWindow",   [](PPCToolbox& tb) { if (auto* w = tb.findWindow(tb.argU32(0))) w->visible = false; });
    reg("FrontWindow",  [](PPCToolbox& tb) { auto* w = tb.frontWindow(); tb.retU32(w ? w->ptr : 0u); });
    reg("SelectWindow", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        for (size_t i = 0; i < tb.windows_.size(); ++i) {
            if (tb.windows_[i].ptr == p) {
                if (i + 1u < tb.windows_.size()) {
                    // Redraw previously active front window inactive (clears active pinstripes)
                    for (auto it = tb.windows_.rbegin(); it != tb.windows_.rend(); ++it) {
                        if (it->visible && it->hilited && it->ptr != p) {
                            it->hilited = false;
                            tb.mem_.write8(it->ptr + 111u, 0u);
                            tb.drawWindowChrome(*it, false, false);
                            break;
                        }
                    }
                    PPCWindow tmp = tb.windows_[i];
                    tmp.hilited = true;
                    tb.mem_.write8(tmp.ptr + 111u, 1u);
                    tb.windows_.erase(tb.windows_.begin() + static_cast<ptrdiff_t>(i));
                    tb.windows_.push_back(tmp);
                    tb.mem_.write32(lm::WindowList, tb.windows_.back().ptr);
                    if (tmp.visible) tb.drawWindowChrome(tb.windows_.back(), true, false);
                }
                break;
            }
        }
    });
    reg("BringToFront", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        for (size_t i = 0; i < tb.windows_.size(); ++i) {
            if (tb.windows_[i].ptr == p) {
                PPCWindow tmp = tb.windows_[i];
                tb.windows_.erase(tb.windows_.begin() + static_cast<ptrdiff_t>(i));
                tb.windows_.push_back(tmp);
                break;
            }
        }
    });
    reg("BeginUpdate",  [](PPCToolbox& tb) { if (auto* w = tb.findWindow(tb.argU32(0))) w->needsUpdate = false; });
    reg("EndUpdate",    [](PPCToolbox& tb) {
        if (auto* w = tb.findWindow(tb.argU32(0))) {
            if (uint32_t ur = tb.mem_.read32(w->ptr + 122u)) tb.setRegionRect(ur, {0, 0, 0, 0});
        }
    });
    reg("InvalRect",    [](PPCToolbox& tb) {
        if (auto* w = tb.findWindow(tb.currentPort_); w && tb.argU32(0)) {
            tb.invalWindowRect(*w, tb.mem_.readRect(tb.argU32(0)));
        }
    });
    reg("InvalRgn",     [](PPCToolbox& tb) {
        if (auto* w = tb.findWindow(tb.currentPort_); w && tb.argU32(0)) {
            tb.invalWindowRgn(*w, tb.argU32(0));
        }
    });
    reg("ValidRect",    [](PPCToolbox& tb) {
        if (auto* w = tb.findWindow(tb.currentPort_); w && tb.argU32(0)) {
            tb.validWindowRect(*w, tb.mem_.readRect(tb.argU32(0)));
        }
    });
    reg("ValidRgn",     [](PPCToolbox& tb) {
        if (auto* w = tb.findWindow(tb.currentPort_); w && tb.argU32(0)) {
            tb.validWindowRgn(*w, tb.argU32(0));
        }
    });
    reg("SetWinColor",  [](PPCToolbox& tb) {
        uint32_t winPtr = tb.argU32(0);
        uint32_t ctabH  = tb.argU32(1);
        if (ctabH) tb.winColorTables_[winPtr] = ctabH;
        else tb.winColorTables_.erase(winPtr);
        if (winPtr != 0u) {
            if (auto* w = tb.findWindow(winPtr); w && w->visible) {
                tb.drawWindowChrome(*w, tb.frontWindow() == w, false);
            }
        }
    });
    reg("GetAuxWin",    [](PPCToolbox& tb) {
        uint32_t winPtr = tb.argU32(0);
        uint32_t outPtr = tb.argU32(1);
        auto it = tb.winColorTables_.find(winPtr);
        bool hasCustom = (winPtr != 0u && it != tb.winColorTables_.end() && it->second != 0u);
        uint32_t ctabH = hasCustom ? it->second : tb.ensureDefaultWinColorTable();
        uint32_t auxH  = tb.ensureAuxWinHandle(hasCustom ? winPtr : 0u, ctabH);
        if (outPtr) tb.mem_.write32(outPtr, auxH);
        tb.retBool(hasCustom);
    });
    reg("SetDeskCPat",  [](PPCToolbox& tb) {
        tb.deskCPatHandle_ = tb.argU32(0);
        tb.drawAppChrome();
    });
    reg("SetWTitle",    [](PPCToolbox& tb) {
        if (auto* w = tb.findWindow(tb.argU32(0))) {
            w->title = tb.mem_.readPString(tb.argU32(1));
            if (w->visible) tb.drawWindowChrome(*w, true, false);
        }
    });
    reg("GetWTitle",    [](PPCToolbox& tb) {
        if (auto* w = tb.findWindow(tb.argU32(0))) tb.mem_.writePString(tb.argU32(1), w->title);
    });
    reg("SetWRefCon",   [](PPCToolbox& tb) { if (auto* w = tb.findWindow(tb.argU32(0))) { w->refCon = tb.argU32(1); tb.mem_.write32(w->ptr + 148u, w->refCon); } });
    reg("GetWRefCon",   [](PPCToolbox& tb) { auto* w = tb.findWindow(tb.argU32(0)); tb.retU32(w ? w->refCon : 0u); });
    reg("FindWindow",   [](PPCToolbox& tb) {
        MacPoint pt = unpackPoint(tb.argU32(0));
        uint32_t winOut = tb.argU32(1);
        if (winOut) tb.mem_.write32(winOut, 0u);
        uint16_t mbarH = tb.mem_.read16(lm::MBarHeight);
        if (mbarH > 0u && pt.v < static_cast<int16_t>(mbarH)) { tb.retI16(1); return; } // inMenuBar
        PPCWindow* front = tb.frontWindow();
        for (auto it = tb.windows_.rbegin(); it != tb.windows_.rend(); ++it) {
            if (!it->visible) continue;
            if (it->contentRect.contains(pt.h, pt.v)) {
                if (winOut) tb.mem_.write32(winOut, it->ptr);
                if (windowHasGrowBox(it->procID) && &(*it) == front &&
                    pt.h >= it->contentRect.right - 16 && pt.v >= it->contentRect.bottom - 16) {
                    tb.retI16(5); // inGrow
                    return;
                }
                tb.retI16(3); // inContent
                return;
            }
            int bp = it->procID & 0x0F;
            bool hasTitleBar = (it->procID >= 16) || !(bp == 1 || bp == 2 || bp == 3);
            if (hasTitleBar) {
                MacRect titleBar = {static_cast<int16_t>(it->contentRect.top - 19), it->contentRect.left,
                                    it->contentRect.top, it->contentRect.right};
                if (titleBar.contains(pt.h, pt.v)) {
                    if (winOut) tb.mem_.write32(winOut, it->ptr);
                    if (it->hasGoAway && pt.h < it->contentRect.left + 22) { tb.retI16(6); return; } // inGoAway
                    if (windowHasZoomBox(it->procID) && &(*it) == front && windowZoomRect(*it).contains(pt.h, pt.v)) {
                        tb.retI16(it->zoomed ? 7 : 8); // inZoomIn (7) / inZoomOut (8)
                        return;
                    }
                    tb.retI16(4); // inDrag
                    return;
                }
            }
        }
        tb.retI16(0); // inDesk
    });
    reg("TrackGoAway",  [](PPCToolbox& tb) { tb.retBool(true); });
    reg("DragWindow",   [](PPCToolbox& tb) { tb.handleDragWindow(); });
    reg("MoveWindow",   [](PPCToolbox& tb) {
        tb.moveWindowInternal(tb.argU32(0), tb.argI16(1), tb.argI16(2), tb.argBool(3));
    });
    reg("SizeWindow",   [](PPCToolbox& tb) {
        tb.sizeWindowInternal(tb.argU32(0), tb.argI16(1), tb.argI16(2), tb.argBool(3));
    });
    reg("GetWMgrPort",  [](PPCToolbox& tb) { if (tb.argU32(0)) tb.mem_.write32(tb.argU32(0), tb.wMgrPort_); });
    reg("GetCWMgrPort", [](PPCToolbox& tb) { if (tb.argU32(0)) tb.mem_.write32(tb.argU32(0), tb.wMgrPort_); });
    reg("GetWindowPort",[](PPCToolbox& tb) { tb.retU32(tb.argU32(0)); });
    reg("GetGrayRgn",   [](PPCToolbox& tb) {
        tb.retU32(tb.createRectRegion({20, 0, static_cast<int16_t>(tb.mem_.screenHeight()),
                                       static_cast<int16_t>(tb.mem_.screenWidth())}));
    });
    reg("DrawGrowIcon", [](PPCToolbox& tb) { tb.drawGrowIconInternal(tb.argU32(0)); });
    reg("GrowWindow",   [](PPCToolbox& tb) { tb.handleGrowWindow(); });
    reg("TrackBox",     [](PPCToolbox& tb) { tb.handleTrackBox(); });
    reg("ZoomWindow",   [](PPCToolbox& tb) { tb.zoomWindowInternal(tb.argU32(0), tb.argI16(1), tb.argBool(2)); });
    reg("CalcVis",       [](PPCToolbox&) {});
    reg("CalcVisBehind", [](PPCToolbox&) {});
    reg("PaintOne",      [](PPCToolbox&) {});
    reg("PaintBehind",   [](PPCToolbox&) {});
    reg("DisposeMenu",   [](PPCToolbox& tb) { tb.mem_.disposeHandle(tb.argU32(0)); });
    reg("SetItemMark",   [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0); int16_t idx = tb.argI16(1); uint8_t mark = static_cast<uint8_t>(tb.argU32(2) & 0xFFu);
        if (auto* m = tb.findMenuByHandle(h); m && idx >= 1 && static_cast<size_t>(idx) <= m->items.size()) {
            m->items[static_cast<size_t>(idx - 1)].markChar = mark;
            m->items[static_cast<size_t>(idx - 1)].checked  = (mark != 0u);
        }
    });
    reg("GetItemMark",   [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0); int16_t idx = tb.argI16(1); uint32_t outPtr = tb.argU32(2);
        uint16_t mk = 0;
        if (auto* m = tb.findMenuByHandle(h); m && idx >= 1 && static_cast<size_t>(idx) <= m->items.size()) {
            const auto& it = m->items[static_cast<size_t>(idx - 1)];
            mk = it.markChar ? it.markChar : (it.checked ? 0x12u : 0u);
        }
        if (outPtr) tb.mem_.write16(outPtr, mk);
    });
    reg("CalcMenuSize",  [](PPCToolbox&) {});
    reg("CloseDeskAcc",  [](PPCToolbox&) {});
    reg("LockMemory",    [](PPCToolbox& tb) { tb.retI16(0); });
    reg("UnlockMemory",  [](PPCToolbox& tb) { tb.retI16(0); });
    reg("GetZone",       [](PPCToolbox& tb) { tb.retU32(HEAP_BASE); });
    reg("SetZone",       [](PPCToolbox&) {});
    reg("SystemZone",    [](PPCToolbox& tb) { tb.retU32(HEAP_BASE); });
    reg("GetToolTrapAddress", [](PPCToolbox& tb) {
        uint16_t t = static_cast<uint16_t>(tb.argU32(0) & 0x0FFFu);
        tb.retU32(ROM_BASE + 0x10000u + static_cast<uint32_t>(t) * 4u);
    });
    reg("DIBadMount",    [](PPCToolbox& tb) { tb.retI16(0); });
    reg("PPostEvent", [](PPCToolbox& tb) {
        PPCEvent e;
        e.what      = tb.argU16(0);
        e.message   = tb.argU32(1);
        e.when      = tb.ticks_;
        e.where     = tb.mousePos_;
        e.modifiers = tb.curModifiers_;
        uint32_t qEl = tb.mem_.newPtr(24u, true);
        if (qEl) {
            tb.mem_.write16(qEl + 4u, 4u); // evType = 4
            tb.mem_.write16(qEl + 6u, e.what);
            tb.mem_.write32(qEl + 8u, e.message);
            tb.mem_.write32(qEl + 12u, e.when);
            tb.mem_.writePoint(qEl + 16u, e.where);
            tb.mem_.write16(qEl + 20u, e.modifiers);
            e.evQElPtr = qEl;
        }
        tb.events_.push_back(e);
        if (tb.argU32(2)) tb.mem_.write32(tb.argU32(2), qEl);
        tb.retI16(0);
    });
    reg("IsDialogEvent", [](PPCToolbox& tb) {
        if (tb.dialogs_.empty()) { tb.retBool(false); return; }
        uint32_t evtPtr = tb.argU32(0);
        uint16_t what = evtPtr ? tb.mem_.read16(evtPtr) : 0u;
        tb.retBool(what == 1u || what == 3u || what == 5u || what == 6u || what == 8u);
    });
    reg("DialogSelect",  [](PPCToolbox& tb) {
        uint32_t evtPtr = tb.argU32(0), dlgOut = tb.argU32(1), itemOut = tb.argU32(2);
        if (tb.dialogs_.empty() || !evtPtr) { tb.retBool(false); return; }
        auto& d = tb.dialogs_.back();
        uint16_t what = tb.mem_.read16(evtPtr);
        if (what == 6u) { // updateEvt
            tb.drawDialog(d.ptr);
            if (auto* w = tb.findWindow(d.ptr)) w->needsUpdate = false;
            tb.retBool(false);
            return;
        }
        if (what == 3u) { // keyDown
            uint8_t ch = static_cast<uint8_t>(tb.mem_.read32(evtPtr + 2u) & 0xFFu);
            if (ch == '\r' || ch == 0x03u) { // Return / Enter -> default item 1 (OK)
                if (dlgOut)  tb.mem_.write32(dlgOut, d.ptr);
                if (itemOut) tb.mem_.write16(itemOut, 1u);
                tb.retBool(true);
                return;
            }
            if (ch == 0x1Bu) { // Esc -> item 2 (Cancel)
                if (dlgOut)  tb.mem_.write32(dlgOut, d.ptr);
                if (itemOut) tb.mem_.write16(itemOut, 2u);
                tb.retBool(true);
                return;
            }
        }
        if (what == 1u) { // mouseDown
            MacPoint gPt = tb.mem_.readPoint(evtPtr + 10u);
            MacPoint lPt = {static_cast<int16_t>(gPt.v - d.bounds.top),
                            static_cast<int16_t>(gPt.h - d.bounds.left)};
            for (size_t i = 0; i < d.items.size(); ++i) {
                if (!d.items[i].hidden && d.items[i].box.contains(lPt.h, lPt.v)) {
                    if (dlgOut)  tb.mem_.write32(dlgOut, d.ptr);
                    if (itemOut) tb.mem_.write16(itemOut, static_cast<uint16_t>(i + 1));
                    tb.retBool(true);
                    return;
                }
            }
        }
        tb.retBool(false);
    });
    reg("LGetSelect", [](PPCToolbox& tb) {
        bool next = tb.argBool(0); uint32_t cellPtr = tb.argU32(1); uint32_t h = tb.argU32(2);
        MacPoint c = cellPtr ? tb.mem_.readPoint(cellPtr) : MacPoint{0, 0};
        for (const auto& l : tb.lists_) {
            if (l.handle != h) continue;
            if (!next) {
                uint32_t k = packPoint(c);
                auto it = l.selected.find(k);
                tb.retBool(it != l.selected.end() && it->second);
                return;
            }
            for (int r = c.v; r < l.dataBounds.bottom; ++r) {
                for (int col = (r == c.v ? c.h : l.dataBounds.left); col < l.dataBounds.right; ++col) {
                    uint32_t k = packPoint({static_cast<int16_t>(r), static_cast<int16_t>(col)});
                    auto it = l.selected.find(k);
                    if (it != l.selected.end() && it->second) {
                        if (cellPtr) tb.mem_.writePoint(cellPtr, {static_cast<int16_t>(r), static_cast<int16_t>(col)});
                        tb.retBool(true);
                        return;
                    }
                }
            }
        }
        tb.retBool(false);
    });
    reg("LAutoScroll", [](PPCToolbox&) {});
    reg("GetMenuItemText", [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0); int16_t idx = tb.argI16(1); uint32_t out = tb.argU32(2);
        std::string txt;
        for (const auto& m : tb.menus_) {
            if (m.handle == h && idx >= 1 && static_cast<size_t>(idx) <= m.items.size()) {
                txt = m.items[static_cast<size_t>(idx - 1)].text;
                break;
            }
        }
        if (out) tb.mem_.writePString(out, txt);
    });
    reg("SetMenuItemText", [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0); int16_t idx = tb.argI16(1); std::string txt = tb.mem_.readPString(tb.argU32(2));
        for (auto& m : tb.menus_) {
            if (m.handle == h && idx >= 1 && static_cast<size_t>(idx) <= m.items.size()) {
                m.items[static_cast<size_t>(idx - 1)].text = txt;
                break;
            }
        }
    });
    reg("InsertMenuItem", [](PPCToolbox& tb) {
        if (auto* m = tb.findMenuByHandle(tb.argU32(0))) {
            tb.insertMenuItemsSpec(*m, tb.mem_.readPString(tb.argU32(1)), tb.argI16(2));
        }
    });
    reg("InsMenuItem", handlerTable_["InsertMenuItem"]);
    reg("DeleteMenuItem", [](PPCToolbox& tb) {
        if (auto* m = tb.findMenuByHandle(tb.argU32(0))) {
            int16_t idx = tb.argI16(1);
            if (idx >= 1 && static_cast<size_t>(idx) <= m->items.size()) {
                m->items.erase(m->items.begin() + static_cast<ptrdiff_t>(idx - 1));
            }
        }
    });
    reg("DelMenuItem", handlerTable_["DeleteMenuItem"]);
    reg("SetItemStyle", [](PPCToolbox& tb) {
        if (auto* m = tb.findMenuByHandle(tb.argU32(0))) {
            int16_t idx = tb.argI16(1);
            if (idx >= 1 && static_cast<size_t>(idx) <= m->items.size()) {
                m->items[static_cast<size_t>(idx - 1)].style = static_cast<uint8_t>(tb.argU32(2) & 0xFFu);
            }
        }
    });
    reg("GetItemStyle", [](PPCToolbox& tb) {
        uint8_t st = 0;
        if (auto* m = tb.findMenuByHandle(tb.argU32(0))) {
            int16_t idx = tb.argI16(1);
            if (idx >= 1 && static_cast<size_t>(idx) <= m->items.size()) {
                st = m->items[static_cast<size_t>(idx - 1)].style;
            }
        }
        if (tb.argU32(2)) tb.mem_.write8(tb.argU32(2), st);
    });
    reg("SetItemIcon", [](PPCToolbox& tb) {
        if (auto* m = tb.findMenuByHandle(tb.argU32(0))) {
            int16_t idx = tb.argI16(1);
            if (idx >= 1 && static_cast<size_t>(idx) <= m->items.size()) {
                m->items[static_cast<size_t>(idx - 1)].icon = static_cast<uint8_t>(tb.argU32(2) & 0xFFu);
            }
        }
    });
    reg("GetItemIcon", [](PPCToolbox& tb) {
        uint8_t ic = 0;
        if (auto* m = tb.findMenuByHandle(tb.argU32(0))) {
            int16_t idx = tb.argI16(1);
            if (idx >= 1 && static_cast<size_t>(idx) <= m->items.size()) {
                ic = m->items[static_cast<size_t>(idx - 1)].icon;
            }
        }
        if (tb.argU32(2)) tb.mem_.write16(tb.argU32(2), static_cast<uint16_t>(ic) << 8);
    });
    reg("PopUpMenuSelect",     [](PPCToolbox& tb) { tb.handlePopUpMenuSelect(); });
    reg("HMGetHelpMenuHandle", [](PPCToolbox& tb) { if (tb.argU32(0)) tb.mem_.write32(tb.argU32(0), 0u); tb.retI16(-850); });
    reg("OpenDeskAcc",         [](PPCToolbox& tb) { tb.retI16(0); });

    // Time Manager / VBL / Power / SysEnvirons / BitTst / RelString / Scrap / Printing
    reg("SysEnvirons", [](PPCToolbox& tb) {
        uint32_t w = tb.argU32(1);
        if (w) {
            tb.mem_.write16(w + 0u,  2u);                                      // environsVersion
            tb.mem_.write16(w + 2u,  67u);                                     // machineType (PowerMac)
            tb.mem_.write16(w + 4u,  0x0755u);                                 // systemVersion 7.5.5
            tb.mem_.write16(w + 6u,  3u);                                      // processor (env68020)
            tb.mem_.write8 (w + 8u,  1u);                                      // hasFPU
            tb.mem_.write8 (w + 9u,  1u);                                      // hasColorQD
            tb.mem_.write16(w + 10u, 4u);                                      // keyBoardType
            tb.mem_.write16(w + 12u, 58u);                                     // atDrvrVersNum
            tb.mem_.write16(w + 14u, static_cast<uint16_t>(MacVFS::SYS_WD_REFNUM)); // sysVRefNum
        }
        tb.retI16(0);
    });
    reg("GetTime", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        if (!p) return;
        std::time_t now = std::time(nullptr);
        std::tm lt{};
#if defined(_MSC_VER)
        localtime_s(&lt, &now);
#elif defined(_WIN32)
        if (std::tm* ptm = std::localtime(&now)) lt = *ptm;
#else
        localtime_r(&now, &lt);
#endif
        tb.mem_.write16(p + 0u,  static_cast<uint16_t>(lt.tm_year + 1900));
        tb.mem_.write16(p + 2u,  static_cast<uint16_t>(lt.tm_mon + 1));
        tb.mem_.write16(p + 4u,  static_cast<uint16_t>(lt.tm_mday));
        tb.mem_.write16(p + 6u,  static_cast<uint16_t>(lt.tm_hour));
        tb.mem_.write16(p + 8u,  static_cast<uint16_t>(lt.tm_min));
        tb.mem_.write16(p + 10u, static_cast<uint16_t>(lt.tm_sec));
        tb.mem_.write16(p + 12u, static_cast<uint16_t>(lt.tm_wday + 1));
    });
    reg("RelString", [](PPCToolbox& tb) {
        std::string s1 = tb.mem_.readPString(tb.argU32(0));
        std::string s2 = tb.mem_.readPString(tb.argU32(1));
        bool caseSens = tb.argBool(2);
        size_t n = std::min(s1.size(), s2.size());
        for (size_t i = 0; i < n; ++i) {
            unsigned char c1 = static_cast<unsigned char>(s1[i]);
            unsigned char c2 = static_cast<unsigned char>(s2[i]);
            if (!caseSens) { c1 = static_cast<unsigned char>(std::tolower(c1)); c2 = static_cast<unsigned char>(std::tolower(c2)); }
            if (c1 != c2) { tb.retI16(c1 < c2 ? -1 : 1); return; }
        }
        tb.retI16(s1.size() == s2.size() ? 0 : (s1.size() < s2.size() ? -1 : 1));
    });
    reg("BitTst", [](PPCToolbox& tb) {
        uint32_t ptr = tb.argU32(0); int32_t bit = tb.argI32(1);
        if (!ptr || bit < 0) { tb.retBool(false); return; }
        uint8_t b = tb.mem_.read8(ptr + static_cast<uint32_t>(bit >> 3));
        tb.retBool((b & (0x80u >> (bit & 7))) != 0u);
    });
    reg("InsTime", [](PPCToolbox& tb) {
        uint32_t qElem = tb.argU32(0);
        if (!qElem) return;
        uint16_t qt = tb.mem_.read16(qElem + 4u) & 0x7FFFu;
        tb.mem_.write16(qElem + 4u, qt);
        PPCTMTask task;
        task.addr = qElem;
        tb.tmTasks_[qElem] = task;
    });
    reg("InsXTime", handlerTable_["InsTime"]);
    reg("PrimeTime", [](PPCToolbox& tb) {
        uint32_t qElem = tb.argU32(0);
        int32_t  count = tb.argI32(1);
        if (!qElem) return;
        auto& task = tb.tmTasks_[qElem];
        task.addr         = qElem;
        task.initialCount = count;
        task.active       = true;
        task.startTime    = std::chrono::steady_clock::now();
        uint16_t qt = tb.mem_.read16(qElem + 4u) | 0x8000u; // active bit
        tb.mem_.write16(qElem + 4u, qt);
        tb.mem_.write32(qElem + 10u, static_cast<uint32_t>(count)); // tmCount
    });
    reg("RmvTime", [](PPCToolbox& tb) {
        uint32_t qElem = tb.argU32(0);
        if (!qElem) return;
        auto it = tb.tmTasks_.find(qElem);
        if (it != tb.tmTasks_.end() && it->second.active) {
            auto elapsedUs = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - it->second.startTime).count();
            int32_t rem = 0;
            if (it->second.initialCount < 0) {
                // Extended Time Manager negative count = microseconds (counts up toward 0)
                int64_t r = static_cast<int64_t>(it->second.initialCount) + std::max<int64_t>(1, elapsedUs);
                rem = (r > 0) ? 0 : static_cast<int32_t>(r);
            } else {
                // Positive count = milliseconds (counts down toward 0)
                int64_t r = static_cast<int64_t>(it->second.initialCount) - (elapsedUs / 1000LL);
                rem = (r < 0) ? 0 : static_cast<int32_t>(r);
            }
            tb.mem_.write32(qElem + 10u, static_cast<uint32_t>(rem));
            tb.mem_.write16(qElem + 4u, tb.mem_.read16(qElem + 4u) & 0x7FFFu);
            tb.tmTasks_.erase(it);
        } else {
            tb.mem_.write16(qElem + 4u, tb.mem_.read16(qElem + 4u) & 0x7FFFu);
        }
    });
    reg("VInstall",    [](PPCToolbox& tb) {
        uint32_t qElem = tb.argU32(0);
        if (qElem && std::find(tb.vblTasks_.begin(), tb.vblTasks_.end(), qElem) == tb.vblTasks_.end()) {
            tb.vblTasks_.push_back(qElem);
        }
        tb.retI16(0);
    });
    reg("VRemove",     [](PPCToolbox& tb) {
        uint32_t qElem = tb.argU32(0);
        auto it = std::find(tb.vblTasks_.begin(), tb.vblTasks_.end(), qElem);
        if (it != tb.vblTasks_.end()) tb.vblTasks_.erase(it);
        tb.retI16(0);
    });
    reg("EnableIdle",  [](PPCToolbox&) {});
    reg("DisableIdle", [](PPCToolbox&) {});
    // ---- Multi-Flavor Scrap Manager (ZeroScrap/PutScrap/GetScrap/InfoScrap/LoadScrap/UnloadScrap) ----
    struct ScrapHelper {
        static void syncHandle(PPCToolbox& tb) {
            size_t total = 0;
            for (const auto& kv : tb.scrapFlavors_) total += 8u + kv.second.size() + (kv.second.size() & 1u);
            if (!tb.scrapHandle_) tb.scrapHandle_ = tb.mem_.newHandle(static_cast<uint32_t>(total), false);
            else tb.mem_.setHandleSize(tb.scrapHandle_, static_cast<uint32_t>(total));
            uint32_t p = tb.scrapHandle_ ? tb.mem_.derefHandle(tb.scrapHandle_) : 0u;
            if (!p) return;
            uint32_t off = 0;
            for (const auto& kv : tb.scrapFlavors_) {
                tb.mem_.write32(p + off, kv.first);
                tb.mem_.write32(p + off + 4u, static_cast<uint32_t>(kv.second.size()));
                if (!kv.second.empty()) tb.mem_.writeBytes(p + off + 8u, kv.second.data(), static_cast<uint32_t>(kv.second.size()));
                off += 8u + static_cast<uint32_t>(kv.second.size() + (kv.second.size() & 1u));
            }
        }
    };
    reg("ZeroScrap",   [](PPCToolbox& tb) {
        tb.scrapText_.clear();
        tb.scrapFlavors_.clear();
        ++tb.scrapCount_;
        ScrapHelper::syncHandle(tb);
        tb.retI32(0);
    });
    reg("PutScrap",    [](PPCToolbox& tb) {
        int32_t len = tb.argI32(0); uint32_t type = tb.argU32(1); uint32_t src = tb.argU32(2);
        if (len < 0) { tb.retI32(-50); return; }
        std::vector<uint8_t> bytes(static_cast<size_t>(len));
        if (src && len > 0) tb.mem_.readBytes(src, bytes.data(), static_cast<uint32_t>(len));
        tb.scrapFlavors_[type] = bytes;
        if (type == fourCC("TEXT")) {
            tb.scrapText_.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            if (tb.onSetClipboard) tb.onSetClipboard(tb.scrapText_);
        }
        ++tb.scrapCount_;
        ScrapHelper::syncHandle(tb);
        tb.retI32(0);
    });
    reg("GetScrap",    [](PPCToolbox& tb) {
        uint32_t hDest = tb.argU32(0); uint32_t type = tb.argU32(1); uint32_t offsetPtr = tb.argU32(2);
        if (type == fourCC("TEXT") && tb.onGetClipboard) {
            std::string host = tb.onGetClipboard();
            if (!host.empty() && host != tb.scrapText_) {
                tb.scrapText_ = host;
                tb.scrapFlavors_[fourCC("TEXT")].assign(host.begin(), host.end());
                ++tb.scrapCount_;
                ScrapHelper::syncHandle(tb);
            }
        }
        auto it = tb.scrapFlavors_.find(type);
        if (it == tb.scrapFlavors_.end()) {
            if (type == fourCC("TEXT") && !tb.scrapText_.empty()) {
                tb.scrapFlavors_[fourCC("TEXT")].assign(tb.scrapText_.begin(), tb.scrapText_.end());
                it = tb.scrapFlavors_.find(type);
            } else {
                tb.retI32(-102); // noTypeErr
                return;
            }
        }
        uint32_t off = 0;
        for (const auto& kv : tb.scrapFlavors_) {
            if (kv.first == type) break;
            off += 8u + static_cast<uint32_t>(kv.second.size() + (kv.second.size() & 1u));
        }
        if (offsetPtr) tb.mem_.write32(offsetPtr, off + 8u);
        const auto& bytes = it->second;
        if (hDest) {
            if (!tb.mem_.setHandleSize(hDest, static_cast<uint32_t>(bytes.size()))) {
                tb.retI32(-108); // memFullErr
                return;
            }
            if (!bytes.empty()) tb.mem_.writeBytes(tb.mem_.derefHandle(hDest), bytes.data(), static_cast<uint32_t>(bytes.size()));
        }
        tb.retI32(static_cast<int32_t>(bytes.size()));
    });
    reg("InfoScrap",   [](PPCToolbox& tb) {
        ScrapHelper::syncHandle(tb);
        uint32_t total = tb.scrapHandle_ ? tb.mem_.getHandleSize(tb.scrapHandle_) : 0u;
        if (!tb.scrapInfoPtr_) tb.scrapInfoPtr_ = tb.mem_.newPtr(16u, true);
        if (tb.scrapInfoPtr_) {
            tb.mem_.write32(tb.scrapInfoPtr_ + 0u, total);
            tb.mem_.write32(tb.scrapInfoPtr_ + 4u, tb.scrapHandle_);
            tb.mem_.write16(tb.scrapInfoPtr_ + 8u, static_cast<uint16_t>(tb.scrapCount_));
            tb.mem_.write16(tb.scrapInfoPtr_ + 10u, 1u); // scrapState = positive (in memory)
            tb.mem_.write32(tb.scrapInfoPtr_ + 12u, 0u); // scrapName = nil
        }
        tb.retU32(tb.scrapInfoPtr_);
    });
    reg("LoadScrap",   [](PPCToolbox& tb) { tb.retI32(0); });
    reg("UnloadScrap", [](PPCToolbox& tb) { tb.retI32(0); });

    // ---- Date/Time (1904-epoch DateTimeRec & 64-bit LongDateRec) & MacRoman Text Utilities ----
    struct DateTextHelper {
        static int64_t floorDiv(int64_t a, int64_t b) {
            int64_t q = a / b, r = a % b;
            return (r != 0 && ((r < 0) != (b < 0))) ? q - 1 : q;
        }
        static int64_t daysFromCivil(int64_t y, int m, int d) {
            int64_t adjM = m - 1, dy = floorDiv(adjM, 12);
            y += dy; m = static_cast<int>(adjM - dy * 12) + 1;
            int64_t yy = y - (m <= 2 ? 1 : 0);
            int64_t era = (yy >= 0 ? yy : yy - 399) / 400;
            int64_t yoe = yy - era * 400;
            int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
            return era * 146097 + (yoe * 365 + yoe / 4 - yoe / 100 + doy) - 719468 + 24107;
        }
        static void civilFromDays(int64_t z, int64_t& y, int& m, int& d, int& dow1, int& doy1, int& week1) {
            int64_t z70 = z - 24107 + 719468;
            int64_t era = (z70 >= 0 ? z70 : z70 - 146096) / 146097;
            int64_t doe = z70 - era * 146097;
            int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
            y = yoe + era * 400;
            int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
            int64_t mp = (5 * doy + 2) / 153;
            d = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
            m = static_cast<int>(mp + (mp < 10 ? 3 : -9));
            if (m <= 2) y += 1;
            int64_t mod7 = (z + 5) % 7; if (mod7 < 0) mod7 += 7;
            dow1 = static_cast<int>(mod7 + 1);
            int64_t jan1 = daysFromCivil(y, 1, 1);
            doy1 = static_cast<int>(z - jan1 + 1);
            int64_t jan1Dow0 = (jan1 + 5) % 7; if (jan1Dow0 < 0) jan1Dow0 += 7;
            week1 = static_cast<int>(((doy1 - 1 + jan1Dow0) / 7) + 1);
        }
        static uint8_t toUpper(uint8_t c) {
            if (c >= 'a' && c <= 'z') return static_cast<uint8_t>(c - 32);
            switch (c) {
                case 0x8A: return 0x80; case 0x8C: return 0x81; case 0x8D: return 0x82; case 0x8E: return 0x83;
                case 0x96: return 0x84; case 0x9A: return 0x85; case 0x9F: return 0x86; case 0x87: return 0xE7;
                case 0x88: return 0xCB; case 0x89: return 0xE5; case 0x8B: return 0xCC; case 0x8F: return 0xE9;
                case 0x90: return 0xE6; case 0x91: return 0xE8; case 0x92: return 0xEA; case 0x93: return 0xED;
                case 0x94: return 0xEB; case 0x95: return 0xEC; case 0x97: return 0xEE; case 0x98: return 0xF1;
                case 0x99: return 0xEF; case 0x9B: return 0xCD; case 0x9C: return 0xF2; case 0x9D: return 0xF4;
                case 0x9E: return 0xF3; case 0xBE: return 0xAE; case 0xBF: return 0xAF; case 0xCF: return 0xCE;
                case 0xD8: return 0xD9; default: return c;
            }
        }
        static uint8_t toLower(uint8_t c) {
            if (c >= 'A' && c <= 'Z') return static_cast<uint8_t>(c + 32);
            switch (c) {
                case 0x80: return 0x8A; case 0x81: return 0x8C; case 0x82: return 0x8D; case 0x83: return 0x8E;
                case 0x84: return 0x96; case 0x85: return 0x9A; case 0x86: return 0x9F; case 0xE7: return 0x87;
                case 0xCB: return 0x88; case 0xE5: return 0x89; case 0xCC: return 0x8B; case 0xE9: return 0x8F;
                case 0xE6: return 0x90; case 0xE8: return 0x91; case 0xEA: return 0x92; case 0xED: return 0x93;
                case 0xEB: return 0x94; case 0xEC: return 0x95; case 0xEE: return 0x97; case 0xF1: return 0x98;
                case 0xEF: return 0x99; case 0xCD: return 0x9B; case 0xF2: return 0x9C; case 0xF4: return 0x9D;
                case 0xF3: return 0x9E; case 0xAE: return 0xBE; case 0xAF: return 0xBF; case 0xCE: return 0xCF;
                case 0xD9: return 0xD8; default: return c;
            }
        }
        static uint8_t stripDiac(uint8_t c) {
            switch (c) {
                case 0x80: case 0x81: case 0xCB: case 0xCC: case 0xE5: case 0xE7: return 'A';
                case 0x87: case 0x88: case 0x89: case 0x8A: case 0x8B: case 0x8C: return 'a';
                case 0x82: return 'C'; case 0x8D: return 'c';
                case 0x83: case 0xE6: case 0xE8: case 0xE9: return 'E';
                case 0x8E: case 0x8F: case 0x90: case 0x91: return 'e';
                case 0xEA: case 0xEB: case 0xEC: case 0xED: return 'I';
                case 0x92: case 0x93: case 0x94: case 0x95: return 'i';
                case 0x84: return 'N'; case 0x96: return 'n';
                case 0x85: case 0xCD: case 0xEE: case 0xEF: case 0xF1: return 'O';
                case 0x97: case 0x98: case 0x99: case 0x9A: case 0x9B: return 'o';
                case 0x86: case 0xF2: case 0xF3: case 0xF4: return 'U';
                case 0x9C: case 0x9D: case 0x9E: case 0x9F: return 'u';
                case 0xD9: return 'Y'; case 0xD8: return 'y';
                default: return c;
            }
        }
    };
    reg("SecondsToDate", [](PPCToolbox& tb) {
        uint32_t secs = tb.argU32(0), p = tb.argU32(1);
        if (!p) return;
        int64_t y = 0; int m = 0, d = 0, dow = 0, doy = 0, wk = 0;
        DateTextHelper::civilFromDays(static_cast<int64_t>(secs / 86400u), y, m, d, dow, doy, wk);
        uint32_t rem = secs % 86400u;
        tb.mem_.write16(p + 0u, static_cast<uint16_t>(y));
        tb.mem_.write16(p + 2u, static_cast<uint16_t>(m));
        tb.mem_.write16(p + 4u, static_cast<uint16_t>(d));
        tb.mem_.write16(p + 6u, static_cast<uint16_t>(rem / 3600u));
        tb.mem_.write16(p + 8u, static_cast<uint16_t>((rem % 3600u) / 60u));
        tb.mem_.write16(p + 10u, static_cast<uint16_t>(rem % 60u));
        tb.mem_.write16(p + 12u, static_cast<uint16_t>(dow));
    });
    reg("DateToSeconds", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0), outP = tb.argU32(1);
        if (!p || !outP) return;
        int64_t days = DateTextHelper::daysFromCivil(static_cast<int16_t>(tb.mem_.read16(p)),
                                                     static_cast<int16_t>(tb.mem_.read16(p + 2u)),
                                                     static_cast<int16_t>(tb.mem_.read16(p + 4u)));
        int64_t s = days * 86400ll + static_cast<int16_t>(tb.mem_.read16(p + 6u)) * 3600ll +
                    static_cast<int16_t>(tb.mem_.read16(p + 8u)) * 60ll +
                    static_cast<int16_t>(tb.mem_.read16(p + 10u));
        tb.mem_.write32(outP, static_cast<uint32_t>(s));
    });
    reg("LongDateToSeconds", [](PPCToolbox& tb) {
        uint32_t ld = tb.argU32(0), ls = tb.argU32(1);
        if (!ld || !ls) return;
        int64_t y = static_cast<int16_t>(tb.mem_.read16(ld + 2u));
        int64_t days = DateTextHelper::daysFromCivil(y, static_cast<int16_t>(tb.mem_.read16(ld + 4u)),
                                                     static_cast<int16_t>(tb.mem_.read16(ld + 6u)));
        int64_t s = days * 86400ll + static_cast<int16_t>(tb.mem_.read16(ld + 8u)) * 3600ll +
                    static_cast<int16_t>(tb.mem_.read16(ld + 10u)) * 60ll +
                    static_cast<int16_t>(tb.mem_.read16(ld + 12u));
        tb.mem_.write32(ls + 0u, static_cast<uint32_t>(static_cast<uint64_t>(s) >> 32));
        tb.mem_.write32(ls + 4u, static_cast<uint32_t>(static_cast<uint64_t>(s) & 0xFFFFFFFFu));
    });
    reg("LongSecondsToDate", [](PPCToolbox& tb) {
        uint32_t ls = tb.argU32(0), ld = tb.argU32(1);
        if (!ls || !ld) return;
        int64_t s = static_cast<int64_t>((static_cast<uint64_t>(tb.mem_.read32(ls)) << 32) | tb.mem_.read32(ls + 4u));
        int64_t days = DateTextHelper::floorDiv(s, 86400ll);
        int64_t rem  = s - days * 86400ll;
        int64_t y = 0; int m = 0, d = 0, dow = 0, doy = 0, wk = 0;
        DateTextHelper::civilFromDays(days, y, m, d, dow, doy, wk);
        tb.mem_.zeroBytes(ld, 28u);
        tb.mem_.write16(ld + 0u, static_cast<uint16_t>(y < 0 ? -1 : 0));
        tb.mem_.write16(ld + 2u, static_cast<uint16_t>(y));
        tb.mem_.write16(ld + 4u, static_cast<uint16_t>(m));
        tb.mem_.write16(ld + 6u, static_cast<uint16_t>(d));
        int hr = static_cast<int>(rem / 3600ll);
        tb.mem_.write16(ld + 8u, static_cast<uint16_t>(hr));
        tb.mem_.write16(ld + 10u, static_cast<uint16_t>((rem % 3600ll) / 60ll));
        tb.mem_.write16(ld + 12u, static_cast<uint16_t>(rem % 60ll));
        tb.mem_.write16(ld + 14u, static_cast<uint16_t>(dow));
        tb.mem_.write16(ld + 16u, static_cast<uint16_t>(doy));
        tb.mem_.write16(ld + 18u, static_cast<uint16_t>(wk));
        tb.mem_.write16(ld + 20u, static_cast<uint16_t>(hr >= 12 ? 1 : 0));
    });
    struct TextXform {
        static void apply(PPCToolbox& tb, bool toUpper, bool stripD) {
            uint32_t ptr = tb.argU32(0); int32_t len = tb.argI32(1);
            if (!ptr || len <= 0) return;
            for (int32_t i = 0; i < len; ++i) {
                uint8_t c = tb.mem_.read8(ptr + static_cast<uint32_t>(i));
                if (stripD) c = DateTextHelper::stripDiac(c);
                c = toUpper ? DateTextHelper::toUpper(c) : DateTextHelper::toLower(c);
                tb.mem_.write8(ptr + static_cast<uint32_t>(i), c);
            }
        }
    };
    reg("LowercaseText",   [](PPCToolbox& tb) { TextXform::apply(tb, false, false); });
    reg("UppercaseText",   [](PPCToolbox& tb) { TextXform::apply(tb, true,  false); });
    reg("StripDiacritics", [](PPCToolbox& tb) {
        uint32_t ptr = tb.argU32(0); int32_t len = tb.argI32(1);
        if (!ptr || len <= 0) return;
        for (int32_t i = 0; i < len; ++i) {
            uint8_t c = tb.mem_.read8(ptr + static_cast<uint32_t>(i));
            tb.mem_.write8(ptr + static_cast<uint32_t>(i), DateTextHelper::stripDiac(c));
        }
    });
    reg("LowerText",      handlerTable_["LowercaseText"]);
    reg("UpperText",      handlerTable_["UppercaseText"]);
    reg("StripText",      handlerTable_["StripDiacritics"]);
    reg("StripUpperText", [](PPCToolbox& tb) { TextXform::apply(tb, true, true); });
    reg("FindScriptRun",  [](PPCToolbox& tb) {
        int32_t len = tb.argI32(1);
        if (uint32_t outP = tb.argU32(2)) tb.mem_.write32(outP, static_cast<uint32_t>(std::max<int32_t>(0, len)));
        tb.retU32(0u); // ScriptRunStatus {script=smRoman(0), variant=0}
    });

    // ---- QuickTime Image Compression Manager (QuickTimeLib / InterfaceLib) ----
    reg("CodecManagerVersion", [](PPCToolbox& tb) {
        uint32_t vp = tb.argU32(0);
        if (!vp) { tb.retI16(-50); return; }
        tb.mem_.write32(vp, 0x00020500u); // QuickTime 2.5 ICM
        tb.retI16(0);
    });
    reg("GetCodecNameList", [](PPCToolbox& tb) {
        uint32_t outP = tb.argU32(0);
        if (!outP) { tb.retI16(-50); return; }
        uint32_t listP = tb.mem_.newPtr(46u, true);
        if (!listP) { tb.mem_.write32(outP, 0u); tb.retI16(-108); return; }
        uint32_t nameH = tb.mem_.newHandle(32u, true);
        if (nameH) tb.mem_.writePString(tb.mem_.derefHandle(nameH), "None");
        tb.mem_.write16(listP + 0u, 1u);
        tb.mem_.write32(listP + 2u, 0x00010004u);
        tb.mem_.write32(listP + 6u, fourCC("raw "));
        tb.mem_.writePString(listP + 10u, "None");
        tb.mem_.write32(listP + 42u, nameH);
        tb.mem_.write32(outP, listP);
        tb.retI16(0);
    });
    reg("DisposeCodecNameList", [](PPCToolbox& tb) {
        uint32_t listP = tb.argU32(0);
        if (listP) {
            uint32_t nameH = tb.mem_.read32(listP + 42u);
            if (nameH) tb.mem_.disposeHandle(nameH);
            tb.mem_.disposePtr(listP);
        }
        tb.retI16(0);
    });
    reg("GetCodecInfo", [](PPCToolbox& tb) {
        uint32_t infoP = tb.argU32(0), cType = tb.argU32(1), codec = tb.argU32(2);
        if (!infoP) { tb.retI16(-50); return; }
        bool isRaw = (cType == fourCC("raw ")) || (cType == 0u && (codec <= 3u || codec == 0x00010004u));
        tb.mem_.zeroBytes(infoP, 72u);
        if (!isRaw) { tb.retI16(-8961); return; } // noCodecErr
        tb.mem_.writePString(infoP + 0u, "None");
        tb.mem_.write16(infoP + 32u, 1u);
        tb.mem_.write16(infoP + 34u, 1u);
        tb.mem_.write32(infoP + 36u, fourCC("appl"));
        tb.mem_.write32(infoP + 40u, 0x000000B8u);
        tb.mem_.write32(infoP + 44u, 0x00000030u);
        tb.mem_.write32(infoP + 48u, 0x00000038u);
        tb.mem_.write8(infoP + 52u, 255u);
        tb.mem_.write8(infoP + 53u, 255u);
        tb.mem_.write16(infoP + 54u, 10u);
        tb.mem_.write16(infoP + 56u, 10u);
        tb.mem_.write16(infoP + 60u, 1u);
        tb.mem_.write16(infoP + 62u, 1u);
        tb.retI16(0);
    });
    reg("FindCodec", [](PPCToolbox& tb) {
        uint32_t cType = tb.argU32(0);
        uint32_t compOut = tb.argU32(2), decompOut = tb.argU32(3);
        if (cType != fourCC("raw ")) {
            if (compOut) tb.mem_.write32(compOut, 0u);
            if (decompOut) tb.mem_.write32(decompOut, 0u);
            tb.retI16(-8961); return;
        }
        if (compOut) tb.mem_.write32(compOut, 0x00010004u);
        if (decompOut) tb.mem_.write32(decompOut, 0x00010004u);
        tb.retI16(0);
    });
    reg("GetMaxCompressionSize", [](PPCToolbox& tb) {
        uint32_t srcH = tb.argU32(0), rectP = tb.argU32(1);
        int16_t depth = tb.argI16(2);
        uint32_t cType = tb.argU32(4), sizeP = tb.argU32(6);
        if (!sizeP) { tb.retI16(-50); return; }
        if (cType != 0u && cType != fourCC("raw ")) { tb.mem_.write32(sizeP, 0u); tb.retI16(-8961); return; }
        uint32_t srcPm = srcH ? tb.mem_.derefHandle(srcH) : 0u;
        MacRect r = rectP ? tb.mem_.readRect(rectP) : (srcPm ? tb.mem_.readRect(srcPm + 6u) : MacRect{0, 0, 0, 0});
        if (depth <= 0 && srcPm) depth = static_cast<int16_t>(tb.mem_.read16(srcPm + 32u));
        if (depth <= 0) depth = 32;
        int32_t w = std::max<int32_t>(0, r.right - r.left), h = std::max<int32_t>(0, r.bottom - r.top);
        uint64_t rb = ((static_cast<uint64_t>(w) * static_cast<uint64_t>(depth) + 31u) / 32u) * 4u;
        tb.mem_.write32(sizeP, static_cast<uint32_t>(std::min<uint64_t>(rb * static_cast<uint64_t>(h) + 256u, 0x7FFFFFFFu)));
        tb.retI16(0);
    });
    reg("DecompressImage", [](PPCToolbox& tb) {
        uint32_t dataPtr = tb.argU32(0), descH = tb.argU32(1), dstH = tb.argU32(2);
        uint32_t srcRectP = tb.argU32(3), dstRectP = tb.argU32(4);
        if (!dataPtr || !descH || !dstH) { tb.retI16(-50); return; }
        uint32_t descP = tb.mem_.derefHandle(descH), dstPm = tb.mem_.derefHandle(dstH);
        if (!descP || !dstPm) { tb.retI16(-50); return; }
        if (tb.mem_.read32(descP + 4u) != fourCC("raw ")) { tb.retI16(-8961); return; }
        int32_t dw0 = static_cast<int16_t>(tb.mem_.read16(descP + 32u));
        int32_t dh0 = static_cast<int16_t>(tb.mem_.read16(descP + 34u));
        int16_t sDepth = static_cast<int16_t>(tb.mem_.read16(descP + 82u));
        if (dw0 <= 0 || dh0 <= 0 || (sDepth != 16 && sDepth != 32)) { tb.retI16(-8969); return; }
        uint32_t dstBase = tb.mem_.read32(dstPm + 0u), dstRB = tb.mem_.read16(dstPm + 4u) & 0x3FFFu;
        MacRect dstB = tb.mem_.readRect(dstPm + 6u);
        int16_t dDepth = static_cast<int16_t>(tb.mem_.read16(dstPm + 32u));
        if (!dstBase || dstRB == 0u || (dDepth != 8 && dDepth != 16 && dDepth != 32)) { tb.retI16(-50); return; }
        MacRect sr = srcRectP ? tb.mem_.readRect(srcRectP) : MacRect{0, 0, static_cast<int16_t>(dh0), static_cast<int16_t>(dw0)};
        MacRect dr = dstRectP ? tb.mem_.readRect(dstRectP) : dstB;
        int32_t sw = sr.right - sr.left, sh = sr.bottom - sr.top, dw = dr.right - dr.left, dh = dr.bottom - dr.top;
        if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) { tb.retI16(0); return; }
        uint32_t sRB = static_cast<uint32_t>(dw0) * static_cast<uint32_t>(sDepth / 8);
        for (int32_t dy = 0; dy < dh; ++dy) {
            int32_t py = dr.top + dy;
            if (py < dstB.top || py >= dstB.bottom) continue;
            int32_t sy = std::clamp<int32_t>(sr.top + (dy * sh) / dh, 0, dh0 - 1);
            uint32_t dRow = dstBase + static_cast<uint32_t>(py - dstB.top) * dstRB;
            uint32_t sRow = dataPtr + static_cast<uint32_t>(sy) * sRB;
            for (int32_t dx = 0; dx < dw; ++dx) {
                int32_t px = dr.left + dx;
                if (px < dstB.left || px >= dstB.right) continue;
                int32_t sx = std::clamp<int32_t>(sr.left + (dx * sw) / dw, 0, dw0 - 1);
                uint8_t r = 0, g = 0, b = 0;
                if (sDepth == 32) {
                    uint32_t sp = sRow + static_cast<uint32_t>(sx) * 4u;
                    r = tb.mem_.read8(sp + 1u); g = tb.mem_.read8(sp + 2u); b = tb.mem_.read8(sp + 3u);
                } else {
                    uint16_t v = tb.mem_.read16(sRow + static_cast<uint32_t>(sx) * 2u);
                    r = static_cast<uint8_t>((((v >> 10) & 0x1Fu) * 255u) / 31u);
                    g = static_cast<uint8_t>((((v >> 5)  & 0x1Fu) * 255u) / 31u);
                    b = static_cast<uint8_t>(((v         & 0x1Fu) * 255u) / 31u);
                }
                int32_t lx = px - dstB.left;
                if (dDepth == 32) {
                    tb.mem_.write32(dRow + static_cast<uint32_t>(lx) * 4u, (uint32_t(r) << 16) | (uint32_t(g) << 8) | b);
                } else if (dDepth == 16) {
                    tb.mem_.write16(dRow + static_cast<uint32_t>(lx) * 2u,
                                    static_cast<uint16_t>(((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3)));
                } else {
                    tb.mem_.write8(dRow + static_cast<uint32_t>(lx), tb.qd_.nearestClutIndex({r, g, b}));
                }
            }
        }
        tb.retI16(0);
    });

    // =========================================================================
    // Native PowerPC MacWeb Browser Engine CFM Imports (WebEngine bridge!)
    // =========================================================================
    reg("WebNav", [](PPCToolbox& tb) {
        if (!tb.web_) return;
        std::string url = tb.readCString(tb.argU32(0), 2048);
        if (url == "@back")          tb.web_->goBack();
        else if (url == "@forward")  tb.web_->goForward();
        else if (url == "@home")     tb.web_->goHome();
        else if (url == "@reload")   tb.web_->reload();
        else if (!url.empty()) {
            auto cit = tb.webCustomPages_.find(url);
            if (cit != tb.webCustomPages_.end()) tb.web_->loadHtml(url, cit->second, false);
            else                                  tb.web_->navigate(url);
        }
        tb.webNeedsRepaint_ = true;
    });
    // View Page Source (Cmd+U) & Page Info (Cmd+I): build host HTML from the CURRENT page and load it
    // under a pseudo-URL (cached so folder tabs restore it via WebNav). Returns 1 on success.
    reg("WebBuildViewSource", [](PPCToolbox& tb) {
        if (!tb.web_) { tb.retI32(0); return; }
        std::string url  = "view-source:" + tb.web_->currentUrl();
        std::string html = tb.web_->buildViewSourceHtml();
        tb.webCustomPages_[url] = html;
        tb.web_->loadHtml(url, html, false);
        tb.webNeedsRepaint_ = true;
        tb.retI32(1);
    });
    reg("WebBuildPageInfo", [](PPCToolbox& tb) {
        if (!tb.web_) { tb.retI32(0); return; }
        std::string url  = "about:page-info?" + tb.web_->currentUrl();
        std::string html = tb.web_->buildPageInfoHtml();
        tb.webCustomPages_[url] = html;
        tb.web_->loadHtml(url, html, false);
        tb.webNeedsRepaint_ = true;
        tb.retI32(1);
    });
    reg("WebBuildStorageInspector", [](PPCToolbox& tb) {
        if (!tb.web_) { tb.retI32(0); return; }
        std::string html = tb.web_->buildStorageInspectorHtml();
        const std::string url = "about:storage";
        tb.webCustomPages_[url] = html;
        tb.web_->loadHtml(url, html, false);
        tb.webNeedsRepaint_ = true;
        tb.retI32(1);
    });

    // Inline Find-in-Page bar (Cmd+F / Cmd+G / Cmd+Shift+G)
    reg("WebSetPrefersDarkMode", [](PPCToolbox& tb) {
        if (!tb.web_) return;
        tb.web_->setPrefersDarkMode(tb.argBool(0));
        tb.webNeedsRepaint_ = true;
    });
    reg("WebPrefersDarkMode", [](PPCToolbox& tb) {
        tb.retI32((tb.web_ && tb.web_->prefersDarkMode()) ? 1 : 0);
    });
    // Text-only browsing: Go -> Load Images (Cmd+Shift+I)
    reg("WebSetLoadImages", [](PPCToolbox& tb) {
        if (!tb.web_) return;
        tb.web_->setLoadImages(tb.argBool(0));
        tb.webNeedsRepaint_ = true;
    });
    reg("WebLoadImages", [](PPCToolbox& tb) {
        tb.retI32((!tb.web_ || tb.web_->loadImages()) ? 1 : 0);
    });
    reg("WebFindInPage", [](PPCToolbox& tb) {
        if (!tb.web_) { tb.retI32(0); return; }
        std::string q = tb.readCString(tb.argU32(0), 255u);
        int n = 0;
        if (q.empty()) tb.web_->clearFind();
        else           n = tb.web_->findInPage(q);
        tb.webNeedsRepaint_ = true;
        tb.retI32(n);
    });
    reg("WebFindNext", [](PPCToolbox& tb) {
        if (!tb.web_) { tb.retI32(-1); return; }
        tb.web_->findNext();
        tb.webNeedsRepaint_ = true;
        tb.retI32(tb.web_->findCurrentIndex());
    });
    reg("WebFindPrev", [](PPCToolbox& tb) {
        if (!tb.web_) { tb.retI32(-1); return; }
        tb.web_->findPrev();
        tb.webNeedsRepaint_ = true;
        tb.retI32(tb.web_->findCurrentIndex());
    });
    reg("WebFindClear", [](PPCToolbox& tb) {
        if (tb.web_) tb.web_->clearFind();
        tb.webNeedsRepaint_ = true;
    });
    reg("WebFindStatusP", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0);
        std::string s;
        if (tb.web_ && !tb.web_->findQuery().empty()) {
            int count = tb.web_->findMatchCount();
            if (count <= 0) {
                s = "Not found";
            } else {
                char b[48];
                std::snprintf(b, sizeof(b), "%d of %d", std::max(0, tb.web_->findCurrentIndex()) + 1, count);
                s = b;
            }
        }
        if (dst) tb.mem_.writePString(dst, s, 40);
        tb.retI32(static_cast<int32_t>(s.size()));
    });

    // Bookmarks (Cmd+D, Bookmarks menu, Go -> Bookmarks...)
    struct BkHelper {
        static std::string cleanTitle(PPCToolbox& tb) {
            std::string t = tb.web_ ? tb.web_->pageTitle() : std::string();
            const std::string kReader = "Reader: ";
            if (t.compare(0, kReader.size(), kReader) == 0) t.erase(0, kReader.size());
            std::string u = tb.web_ ? tb.web_->currentUrl() : std::string();
            if (t.empty() || t == "MacWeb 7.5" || t == u) {
                if (u == "about:home") t = "MacWeb Home";
                else if (u == "about:jstest") t = "JS Test";
                else t = u;
            }
            return t;
        }
        static std::string menuSafe(std::string t) {
            // AppendMenu metacharacters (; ^ ! < / ( ) would split or style the item -> neutralize
            for (char& c : t) {
                if (c == ';' || c == '^' || c == '!' || c == '<' || c == '/' || c == '(') c = ' ';
                if (static_cast<unsigned char>(c) < 0x20u) c = ' ';
            }
            if (!t.empty() && t[0] == '-') t[0] = ' ';
            if (t.size() > 40u) t = t.substr(0, 38) + "..";
            return t.empty() ? std::string("Untitled") : t;
        }
    };
    reg("WebAddBookmark", [](PPCToolbox& tb) {
        if (!tb.web_) { tb.retI32(-1); return; }
        std::string url = tb.web_->currentUrl();
        if (url.empty()) { tb.retI32(-1); return; }
        for (const auto& bk : tb.webBookmarks_) {
            if (bk.second == url) {
                tb.webFlashStatus_ = "Already bookmarked: " + bk.first;
                tb.webFlashUntilTick_ = tb.ticks_ + 180u;
                tb.retI32(-1);
                return;
            }
        }
        std::string title = BkHelper::cleanTitle(tb);
        tb.webBookmarks_.emplace_back(title, url);
        tb.webFlashStatus_ = "Bookmarked: " + title;
        tb.webFlashUntilTick_ = tb.ticks_ + 180u;
        tb.webNeedsRepaint_ = true;
        tb.retI32(static_cast<int32_t>(tb.webBookmarks_.size() - 1u));
    });
    reg("WebBookmarkCount", [](PPCToolbox& tb) {
        tb.retI32(static_cast<int32_t>(tb.webBookmarks_.size()));
    });
    reg("WebBookmarkTitleP", [](PPCToolbox& tb) {
        int32_t idx = tb.argI32(0);
        uint32_t dst = tb.argU32(1);
        std::string t;
        if (idx >= 0 && static_cast<size_t>(idx) < tb.webBookmarks_.size()) {
            t = BkHelper::menuSafe(tb.webBookmarks_[static_cast<size_t>(idx)].first);
        }
        if (dst) tb.mem_.writePString(dst, t, 60);
        tb.retI32(static_cast<int32_t>(t.size()));
    });
    reg("WebNavBookmark", [](PPCToolbox& tb) {
        int32_t idx = tb.argI32(0);
        if (!tb.web_ || idx < 0 || static_cast<size_t>(idx) >= tb.webBookmarks_.size()) { tb.retI32(0); return; }
        const std::string& url = tb.webBookmarks_[static_cast<size_t>(idx)].second;
        auto cit = tb.webCustomPages_.find(url);
        if (cit != tb.webCustomPages_.end()) tb.web_->loadHtml(url, cit->second, false);
        else                                  tb.web_->navigate(url);
        tb.webNeedsRepaint_ = true;
        tb.retI32(1);
    });
    reg("WebShowBookmarks", [](PPCToolbox& tb) {
        if (!tb.web_) { tb.retI32(0); return; }
        auto esc = [](const std::string& s) {
            std::string o;
            for (char c : s) {
                if (c == '<') o += "&lt;";
                else if (c == '>') o += "&gt;";
                else if (c == '&') o += "&amp;";
                else if (c == '"') o += "&quot;";
                else o.push_back(c);
            }
            return o;
        };
        std::string html =
            "<!doctype html><html><head><title>Bookmarks</title><style>"
            "body{font-family:Geneva,Helvetica,sans-serif;margin:24px;background:#fff;color:#111}"
            "h1{font-size:22px;border-bottom:2px solid #2462ce;padding-bottom:6px}"
            "ol{line-height:1.9;font-size:15px}a{color:#0040c0}.u{color:#667;font-size:12px}"
            "</style></head><body><h1>&#9733; MacWeb Bookmarks</h1>";
        if (tb.webBookmarks_.empty()) {
            html += "<p>No bookmarks yet. Press <b>Cmd+D</b> on any page to add one.</p>";
        } else {
            html += "<ol>";
            for (const auto& bk : tb.webBookmarks_) {
                html += "<li><a href=\"" + esc(bk.second) + "\">" + esc(bk.first) + "</a> <span class='u'>" +
                        esc(bk.second) + "</span></li>";
            }
            html += "</ol>";
        }
        html += "<p class='u'>" + std::to_string(tb.webBookmarks_.size()) +
                " bookmark(s) &middot; Cmd+D adds the current page &middot; Bookmarks menu jumps directly</p></body></html>";
        const std::string url = "about:bookmarks";
        tb.webCustomPages_[url] = html;
        tb.web_->loadHtml(url, html, false);
        tb.webNeedsRepaint_ = true;
        tb.retI32(1);
    });
    reg("WebRender", [](PPCToolbox& tb) {
        if (!tb.web_) return;
        uint32_t winPtr = tb.argU32(0);
        uint32_t vpPtr  = tb.argU32(1);
        bool hasSb      = tb.argI32(2) != 0;
        if (!vpPtr) return;
        tb.web_->poll();
        uint32_t targetPort = winPtr ? winPtr : tb.currentPort_;
        if (targetPort) tb.cqd_.syncQuickDrawFromPort(targetPort);
        MacRect vp = tb.mem_.readRect(vpPtr);
        tb.webLastViewport_     = vp;
        tb.webLastWindowPtr_    = targetPort;
        tb.webLastHasScrollbar_ = hasSb;
        tb.webHasRendered_      = true;
        tb.webNeedsRepaint_     = false;
        tb.web_->render(vp, hasSb);
        tb.webLastUrl_          = tb.web_->currentUrl();
        tb.webLastHtmlHash_     = std::hash<std::string>{}(tb.web_->pageHtml());
        tb.webLastScrollY_      = tb.web_->scrollY();
        tb.mem_.markDisplayDirty();
        if (tb.mem_.indexedColorMode()) tb.mem_.markVramDirty();
    });
    reg("WebClick", [](PPCToolbox& tb) {
        if (!tb.web_) { tb.retI32(0); return; }
        int32_t lx     = tb.argI32(0);
        int32_t ly     = tb.argI32(1);
        uint32_t vpPtr = tb.argU32(2);
        int32_t flags  = tb.argI32(3);
        if (!vpPtr) { tb.retI32(0); return; }
        MacRect vp = tb.mem_.readRect(vpPtr);
        tb.webLastViewport_ = vp;
        if (!vp.contains(static_cast<int16_t>(lx), static_cast<int16_t>(ly))) {
            tb.retI32(0);
            return;
        }
        int vx = lx - vp.left;
        int vy = ly - vp.top;
        bool hasSb = tb.webLastHasScrollbar_;
        bool isDbl = ((flags & 1) != 0) || tb.lastClickWasDouble_;
        bool handled = false;
        if (isDbl && (!hasSb || vx < vp.width() - 16)) {
            handled = tb.web_->beginTextSelection(vx, vy, vp, hasSb, /*doubleClick=*/true);
        } else {
            handled = tb.web_->handleClick(vx, vy, vp, hasSb);
            if (!handled || (tb.web_->hasFocusedInput() && !tb.web_->isDraggingScrollbar())) {
                tb.web_->beginTextSelection(vx, vy, vp, hasSb, /*doubleClick=*/false);
            }
        }
        tb.webNeedsRepaint_ = true;
        tb.retI32(handled ? 1 : 0);
    });
    reg("WebKey", [](PPCToolbox& tb) {
        if (!tb.web_) { tb.retI32(0); return; }
        uint8_t ch   = static_cast<uint8_t>(tb.argU32(0) & 0xFFu);
        uint16_t mod = static_cast<uint16_t>(tb.argU32(1) & 0xFFFFu);
        bool cmd     = (mod & 0x0100u) != 0u;
        bool shift   = (mod & 0x0200u) != 0u;
        if (cmd) {
            if (ch == 'a' || ch == 'A') {
                tb.web_->selectAllText();
                tb.webNeedsRepaint_ = true;
                tb.retI32(1);
                return;
            }
            if (ch == 'c' || ch == 'C') {
                std::string sel = tb.web_->hasTextSelection() ? tb.web_->selectedText()
                                                              : tb.web_->copyFocusedInput();
                if (!sel.empty()) {
                    tb.scrapText_ = sel;
                    ++tb.scrapCount_;
                    if (tb.onSetClipboard) tb.onSetClipboard(sel);
                }
                tb.retI32(1);
                return;
            }
            if (ch == 'x' || ch == 'X') {
                std::string cut = tb.web_->hasFocusedInput() ? tb.web_->cutFocusedInput()
                                                             : tb.web_->selectedText();
                if (!cut.empty()) {
                    tb.scrapText_ = cut;
                    ++tb.scrapCount_;
                    if (tb.onSetClipboard) tb.onSetClipboard(cut);
                }
                tb.webNeedsRepaint_ = true;
                tb.retI32(1);
                return;
            }
            if (ch == 'v' || ch == 'V') {
                if (tb.web_->hasFocusedInput()) {
                    std::string clip = tb.onGetClipboard ? tb.onGetClipboard() : tb.scrapText_;
                    if (clip.empty()) clip = tb.scrapText_;
                    if (!clip.empty()) {
                        tb.web_->pasteIntoFocusedInput(clip);
                        tb.webNeedsRepaint_ = true;
                    }
                    tb.retI32(1);
                    return;
                }
            }
        }
        if (tb.web_->hasFocusedInput()) {
            bool used = tb.web_->handleKeyDown(ch, shift, cmd);
            if (used) tb.webNeedsRepaint_ = true;
            tb.retI32(used ? 1 : 0);
            return;
        }
        tb.retI32(0);
    });
    reg("WebPoll", [](PPCToolbox& tb) {
        if (!tb.web_) { tb.retI32(0); return; }
        bool dirty = tb.web_->poll() || tb.webNeedsRepaint_;
        tb.webNeedsRepaint_ = false;
        tb.retI32(dirty ? 1 : 0);
    });
    reg("WebCursorAt", [](PPCToolbox& tb) {
        tb.retI32(tb.updateWebCursorAt(tb.argI32(0), tb.argI32(1)));
    });
    reg("WebScroll", [](PPCToolbox& tb) {
        if (!tb.web_) return;
        tb.web_->scrollBy(tb.argI32(0));
        tb.webNeedsRepaint_ = true;
    });
    reg("WebBack",     [](PPCToolbox& tb) { if (tb.web_) { tb.web_->goBack();    tb.webNeedsRepaint_ = true; } });
    reg("WebFwd",      [](PPCToolbox& tb) { if (tb.web_) { tb.web_->goForward(); tb.webNeedsRepaint_ = true; } });
    reg("WebReload",   [](PPCToolbox& tb) { if (tb.web_) { tb.web_->reload();    tb.webNeedsRepaint_ = true; } });
    reg("WebHome",     [](PPCToolbox& tb) { if (tb.web_) { tb.web_->goHome();    tb.webNeedsRepaint_ = true; } });
    reg("WebToggleJS", [](PPCToolbox& tb) {
        if (!tb.web_) return;
        tb.web_->setJsEnabled(!tb.web_->jsEnabled());
        tb.web_->reload();
        tb.webNeedsRepaint_ = true;
    });
    reg("WebToggleReader", [](PPCToolbox& tb) {
        if (!tb.web_) { tb.retI32(0); return; }
        tb.web_->toggleReaderMode();
        tb.webNeedsRepaint_ = true;
        tb.retI32(tb.web_->isReaderMode() ? 1 : 0);
    });
    reg("WebIsReaderMode", [](PPCToolbox& tb) {
        tb.retI32((tb.web_ && tb.web_->isReaderMode()) ? 1 : 0);
    });
    reg("WebGetTitleP", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0);
        int32_t maxCh = tb.argI32(1);
        if (maxCh <= 0 || maxCh > 44) maxCh = 16;
        std::string t;
        if (tb.web_) {
            t = tb.web_->pageTitle();
            std::string u = tb.web_->currentUrl();
            if (t.empty() || t == "MacWeb 7.5") {
                if (u == "about:home") t = "MacWeb Home";
                else if (u == "about:jstest") t = "JS Test";
                else if (u == "about:console") t = "JS Console";
                else if (!u.empty()) {
                    size_t p = u.find("://");
                    t = (p != std::string::npos) ? u.substr(p + 3) : u;
                    size_t sl = t.find('/');
                    if (sl != std::string::npos && sl > 0) t = t.substr(0, sl);
                } else {
                    t = "New Tab";
                }
            }
        } else {
            t = "New Tab";
        }
        if (static_cast<int32_t>(t.size()) > maxCh) {
            if (maxCh >= 4) t = t.substr(0, static_cast<size_t>(maxCh - 2)) + "..";
            else t.resize(static_cast<size_t>(maxCh));
        }
        if (dst) tb.mem_.writePString(dst, t, static_cast<size_t>(maxCh));
        tb.retI32(static_cast<int32_t>(t.size()));
    });
    reg("WebGetScrollY", [](PPCToolbox& tb) {
        tb.retI32(tb.web_ ? tb.web_->scrollY() : 0);
    });
    reg("WebSetScrollY", [](PPCToolbox& tb) {
        if (!tb.web_) return;
        int32_t want = std::max<int32_t>(0, tb.argI32(0));
        int32_t delta = want - tb.web_->scrollY();
        if (delta != 0) tb.web_->scrollBy(delta);
        tb.webNeedsRepaint_ = true;
    });
    reg("WebGetUrl", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0);
        int32_t maxLen = tb.argI32(1);
        std::string u = tb.web_ ? tb.web_->currentUrl() : "";
        if (dst && maxLen > 0) tb.writeCString(dst, u, static_cast<size_t>(maxLen));
        tb.retI32(static_cast<int32_t>(u.size()));
    });
    reg("WebGetUrlP", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0);
        std::string u = tb.web_ ? tb.web_->currentUrl() : "";
        if (dst) tb.mem_.writePString(dst, u, 200);
        tb.retI32(static_cast<int32_t>(std::min<size_t>(u.size(), 200)));
    });
    reg("WebGetStatus", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0);
        int32_t maxLen = tb.argI32(1);
        std::string s;
        if (tb.web_) {
            if (!tb.web_->hoveredUrl().empty()) {
                s = "Link: " + tb.web_->hoveredUrl();
            } else if (tb.web_->hasTextSelection()) {
                std::string sel = tb.web_->selectedText();
                s = "Selected " + std::to_string(sel.size()) + " chars (Cmd+C to copy)";
            } else {
                s = tb.web_->statusText();
            }
        }
        if (dst && maxLen > 0) tb.writeCString(dst, s, static_cast<size_t>(maxLen));
        tb.retI32(static_cast<int32_t>(s.size()));
    });
    reg("WebGetStatusP", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0);
        std::string s;
        if (!tb.webFlashStatus_.empty() && tb.ticks_ < tb.webFlashUntilTick_) {
            s = tb.webFlashStatus_;
        } else if (tb.web_) {
            if (!tb.web_->hoveredUrl().empty()) {
                s = "Link: " + tb.web_->hoveredUrl();
            } else if (tb.web_->hasTextSelection()) {
                std::string sel = tb.web_->selectedText();
                s = "Selected " + std::to_string(sel.size()) + " chars (Cmd+C to copy)";
            } else {
                s = tb.web_->statusText();
            }
        }
        if (dst) tb.mem_.writePString(dst, s, 200);
        tb.retI32(static_cast<int32_t>(std::min<size_t>(s.size(), 200)));
    });
    reg("WebCopy", [](PPCToolbox& tb) {
        if (!tb.web_) { tb.retI32(0); return; }
        uint32_t dst   = tb.argU32(0);
        int32_t maxLen = tb.argI32(1);
        std::string txt = tb.web_->hasTextSelection() ? tb.web_->selectedText()
                                                      : tb.web_->copyFocusedInput();
        if (!txt.empty()) {
            tb.scrapText_ = txt;
            ++tb.scrapCount_;
            if (tb.onSetClipboard) tb.onSetClipboard(txt);
        }
        if (dst && maxLen > 0) tb.writeCString(dst, txt, static_cast<size_t>(maxLen));
        tb.retI32(static_cast<int32_t>(txt.size()));
    });
    reg("WebSelectAll", [](PPCToolbox& tb) {
        if (!tb.web_) return;
        tb.web_->selectAllText();
        tb.webNeedsRepaint_ = true;
    });
    reg("WebSetUrlFocus", [](PPCToolbox& tb) {
        tb.webUrlBarFocused_ = (tb.argI32(0) != 0);
        if (tb.webUrlBarFocused_ && tb.web_) {
            tb.web_->blurFocusedInput();
        }
    });
    reg("WebGetClipboardP", [](PPCToolbox& tb) {
        std::string txt;
        if (tb.onGetClipboard) txt = tb.onGetClipboard();
        if (txt.empty()) txt = tb.scrapText_;
        std::string clean;
        clean.reserve(txt.size());
        for (unsigned char c : txt) {
            if (c >= 32u && c < 127u) clean.push_back(static_cast<char>(c));
        }
        size_t s0 = 0;
        while (s0 < clean.size() && clean[s0] == ' ') ++s0;
        size_t s1 = clean.size();
        while (s1 > s0 && clean[s1 - 1] == ' ') --s1;
        clean = clean.substr(s0, s1 - s0);
        if (clean.size() > 195u) clean.resize(195u);
        uint32_t dst = tb.argU32(0);
        if (dst && !clean.empty()) {
            tb.mem_.writePString(dst, clean, 195);
            tb.mem_.write8(dst + 1u + static_cast<uint32_t>(clean.size()), 0u);
        }
        tb.retI32(static_cast<int32_t>(clean.size()));
    });
    reg("WebSetClipboardP", [](PPCToolbox& tb) {
        uint32_t src = tb.argU32(0);
        if (!src) { tb.retI32(0); return; }
        std::string txt = tb.mem_.readPString(src);
        if (!txt.empty()) {
            tb.scrapText_ = txt;
            ++tb.scrapCount_;
            if (tb.onSetClipboard) tb.onSetClipboard(txt);
        }
        tb.retI32(static_cast<int32_t>(txt.size()));
    });
    // ---- Mac OS 7.5.5 Printing Manager (LaserWriter 8 / PrintRecord 120B) ----
    reg("PrOpen",       [](PPCToolbox& tb) { tb.prOpen_ = true; tb.prLastErr_ = 0; });
    reg("PrClose",      [](PPCToolbox& tb) { tb.prOpen_ = false; tb.prLastErr_ = 0; });
    reg("PrintDefault", [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        if (h && tb.mem_.getHandleSize(h) >= 120u) {
            uint32_t p = tb.mem_.derefHandle(h);
            tb.mem_.zeroBytes(p, 120u);
            tb.mem_.write16(p + 0u, 3u);                          // iPrVersion
            tb.mem_.write16(p + 2u, 72u); tb.mem_.write16(p + 4u, 72u); // prInfo iHRes/iVRes
            tb.mem_.writeRect(p + 6u, {0, 0, 730, 552});          // rPage (US Letter @ 72 dpi)
            tb.mem_.writeRect(p + 16u, {-31, -30, 761, 582});     // rPaper
            tb.mem_.write16(p + 62u, 1u);                         // prJob.iFstPage
            tb.mem_.write16(p + 64u, 9999u);                      // prJob.iLstPage
            tb.mem_.write16(p + 66u, 1u);                         // prJob.iCopies
        }
        tb.prLastErr_ = 0;
    });
    reg("PrValidate",   [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        bool changed = false;
        if (h && tb.mem_.getHandleSize(h) >= 120u) {
            uint32_t p = tb.mem_.derefHandle(h);
            if (p && tb.mem_.read16(p + 2u) == 0u) {
                tb.mem_.write16(p + 2u, 72u);
                tb.mem_.write16(p + 4u, 72u);
                tb.mem_.writeRect(p + 6u, {0, 0, 730, 552});
                changed = true;
            }
        }
        tb.prLastErr_ = 0;
        tb.retBool(changed);
    });
    reg("PrStlDialog",  [](PPCToolbox& tb) { tb.prLastErr_ = 0; tb.retBool(true); });
    reg("PrJobDialog",  [](PPCToolbox& tb) { tb.prLastErr_ = 0; tb.retBool(true); });
    reg("PrOpenDoc",    [](PPCToolbox& tb) {
        uint32_t pPrPort = tb.argU32(1);
        uint32_t port = pPrPort ? pPrPort : tb.screenPort_;
        if (!port) port = tb.mem_.newPtr(108u, true);
        if (port && (pPrPort || port != tb.screenPort_)) {
            MacRect r{0, 0, 730, 552};
            tb.cqd_.initCGrafPort(port, r, r, tb.cqd_.mainPixMap());
        }
        tb.prLastErr_ = 0;
        tb.retU32(port);
    });
    reg("PrCloseDoc",   [](PPCToolbox& tb) { tb.prLastErr_ = 0; });
    reg("PrOpenPage",   [](PPCToolbox& tb) { tb.prLastErr_ = 0; });
    reg("PrClosePage",  [](PPCToolbox& tb) { tb.prLastErr_ = 0; });
    reg("PrPicFile",    [](PPCToolbox& tb) { tb.prLastErr_ = 0; });
    reg("PrGeneral",    [](PPCToolbox& tb) { tb.prLastErr_ = 0; });
    reg("PrError",      [](PPCToolbox& tb) { tb.retI16(tb.prLastErr_); });
    reg("PrSetError",   [](PPCToolbox& tb) { tb.prLastErr_ = tb.argI16(0); });
    reg("PMCreateSession", [](PPCToolbox& tb) { if (tb.argU32(0)) tb.mem_.write32(tb.argU32(0), 0x00820001u); tb.retI32(0); });
    reg("PMRelease",    [](PPCToolbox& tb) { tb.retI32(0); });

    // ---- Mac OS 7.5.5 Component Manager ----
    auto matchComponent = [](const PPCComponentDesc& c, const Memory& mem, uint32_t lookingPtr) -> bool {
        if (!lookingPtr) return true;
        uint32_t wantType = mem.read32(lookingPtr + 0u);
        uint32_t wantSub  = mem.read32(lookingPtr + 4u);
        uint32_t wantMan  = mem.read32(lookingPtr + 8u);
        uint32_t wantFl   = mem.read32(lookingPtr + 12u);
        uint32_t wantMask = mem.read32(lookingPtr + 16u);
        if (wantType && c.type != wantType) return false;
        if (wantSub  && c.subType != wantSub) return false;
        if (wantMan  && c.manufacturer != wantMan) return false;
        if ((c.flags & wantMask) != (wantFl & wantMask)) return false;
        return true;
    };
    (void)matchComponent;
    reg("CountComponents", [](PPCToolbox& tb) {
        uint32_t looking = tb.argU32(0);
        int32_t cnt = 0;
        for (const auto& c : tb.components_) {
            if (!looking) { ++cnt; continue; }
            uint32_t wt = tb.mem_.read32(looking + 0u), ws = tb.mem_.read32(looking + 4u),
                     wm = tb.mem_.read32(looking + 8u), wf = tb.mem_.read32(looking + 12u),
                     wmk = tb.mem_.read32(looking + 16u);
            if ((!wt || c.type == wt) && (!ws || c.subType == ws) &&
                (!wm || c.manufacturer == wm) && ((c.flags & wmk) == (wf & wmk))) {
                ++cnt;
            }
        }
        tb.retI32(cnt);
    });
    reg("FindNextComponent", [](PPCToolbox& tb) {
        uint32_t prev = tb.argU32(0), looking = tb.argU32(1);
        bool passed = (prev == 0u);
        for (const auto& c : tb.components_) {
            if (!passed) {
                if (c.id == prev) passed = true;
                continue;
            }
            if (looking) {
                uint32_t wt = tb.mem_.read32(looking + 0u), ws = tb.mem_.read32(looking + 4u),
                         wm = tb.mem_.read32(looking + 8u), wf = tb.mem_.read32(looking + 12u),
                         wmk = tb.mem_.read32(looking + 16u);
                if ((wt && c.type != wt) || (ws && c.subType != ws) ||
                    (wm && c.manufacturer != wm) || ((c.flags & wmk) != (wf & wmk))) {
                    continue;
                }
            }
            tb.retU32(c.id);
            return;
        }
        tb.retU32(0u);
    });
    reg("OpenComponent", [](PPCToolbox& tb) {
        uint32_t compId = tb.argU32(0);
        for (const auto& c : tb.components_) {
            if (c.id == compId) {
                uint32_t iid = tb.nextComponentInstId_++;
                tb.componentInstances_[iid] = {iid, compId, 0u, 0};
                tb.retU32(iid);
                return;
            }
        }
        tb.retU32(0u);
    });
    reg("OpenDefaultComponent", [](PPCToolbox& tb) {
        uint32_t wt = tb.argU32(0), ws = tb.argU32(1);
        for (const auto& c : tb.components_) {
            if ((!wt || c.type == wt) && (!ws || c.subType == ws)) {
                uint32_t iid = tb.nextComponentInstId_++;
                tb.componentInstances_[iid] = {iid, c.id, 0u, 0};
                tb.retU32(iid);
                return;
            }
        }
        tb.retU32(0u);
    });
    reg("CloseComponent", [](PPCToolbox& tb) {
        auto it = tb.componentInstances_.find(tb.argU32(0));
        if (it == tb.componentInstances_.end()) { tb.retI16(-3000); return; } // invalidComponentID
        tb.componentInstances_.erase(it);
        tb.retI16(0);
    });
    reg("GetComponentInfo", [](PPCToolbox& tb) {
        uint32_t cid = tb.argU32(0), cdPtr = tb.argU32(1), nameH = tb.argU32(2), infoH = tb.argU32(3);
        // Allow passing either Component or ComponentInstance
        auto iit = tb.componentInstances_.find(cid);
        if (iit != tb.componentInstances_.end()) cid = iit->second.compId;
        for (const auto& c : tb.components_) {
            if (c.id != cid) continue;
            if (cdPtr) {
                tb.mem_.write32(cdPtr + 0u,  c.type);
                tb.mem_.write32(cdPtr + 4u,  c.subType);
                tb.mem_.write32(cdPtr + 8u,  c.manufacturer);
                tb.mem_.write32(cdPtr + 12u, c.flags);
                tb.mem_.write32(cdPtr + 16u, 0u);
            }
            if (nameH && tb.mem_.setHandleSize(nameH, static_cast<uint32_t>(c.name.size() + 1u))) {
                tb.mem_.writePString(tb.mem_.derefHandle(nameH), c.name);
            }
            if (infoH && tb.mem_.setHandleSize(infoH, static_cast<uint32_t>(c.info.size() + 1u))) {
                tb.mem_.writePString(tb.mem_.derefHandle(infoH), c.info);
            }
            tb.retI16(0);
            return;
        }
        tb.retI16(-3000);
    });
    reg("ComponentFunctionImplemented", [](PPCToolbox& tb) {
        int16_t sel = tb.argI16(1);
        bool exists = tb.componentInstances_.count(tb.argU32(0)) != 0u;
        // Standard Component Manager selectors (-6..0: Open/Close/CanDo/Version/Register/Target/Unregister)
        tb.retI32((exists && sel >= -6 && sel <= 0) ? 1 : 0);
    });
    reg("GetComponentVersion", [](PPCToolbox& tb) {
        uint32_t cid = tb.argU32(0);
        auto iit = tb.componentInstances_.find(cid);
        if (iit != tb.componentInstances_.end()) cid = iit->second.compId;
        for (const auto& c : tb.components_) if (c.id == cid) { tb.retI32(static_cast<int32_t>(c.version)); return; }
        tb.retI32(0);
    });
    reg("GetComponentInstanceStorage", [](PPCToolbox& tb) {
        auto it = tb.componentInstances_.find(tb.argU32(0));
        tb.retU32(it != tb.componentInstances_.end() ? it->second.storage : 0u);
    });
    reg("SetComponentInstanceStorage", [](PPCToolbox& tb) {
        auto it = tb.componentInstances_.find(tb.argU32(0));
        if (it != tb.componentInstances_.end()) it->second.storage = tb.argU32(1);
    });
    reg("GetComponentInstanceError", [](PPCToolbox& tb) {
        auto it = tb.componentInstances_.find(tb.argU32(0));
        tb.retI16(it != tb.componentInstances_.end() ? static_cast<int16_t>(it->second.lastErr) : -3000);
    });
    reg("SetComponentInstanceError", [](PPCToolbox& tb) {
        auto it = tb.componentInstances_.find(tb.argU32(0));
        if (it != tb.componentInstances_.end()) it->second.lastErr = tb.argI16(1);
    });

    // ---- Complete Mac OS 7.5.5 List Manager ----
    reg("LNew", [](PPCToolbox& tb) {
        PPCList lst;
        lst.rView      = tb.mem_.readRect(tb.argU32(0));
        lst.dataBounds = tb.mem_.readRect(tb.argU32(1));
        lst.cellSize   = unpackPoint(tb.argU32(2));
        if (lst.cellSize.v <= 0) lst.cellSize.v = 16;
        if (lst.cellSize.h <= 0) {
            int cols = std::max(1, static_cast<int>(lst.dataBounds.right - lst.dataBounds.left));
            lst.cellSize.h = std::max<int16_t>(16, static_cast<int16_t>(lst.rView.width() / cols));
        }
        lst.windowPtr  = tb.argU32(4);
        lst.drawMode   = tb.argBool(5);
        lst.hasHScroll = tb.argBool(7);
        lst.hasVScroll = tb.argBool(8);
        lst.active     = true;
        lst.handle     = tb.mem_.newHandle(112u, true);
        tb.syncListToRam(lst);
        tb.lists_.push_back(std::move(lst));
        if (tb.lists_.back().drawMode) tb.drawList(tb.lists_.back());
        tb.retU32(tb.lists_.back().handle);
    });
    reg("LDispose", [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        tb.lists_.erase(std::remove_if(tb.lists_.begin(), tb.lists_.end(),
            [h](const PPCList& l) { return l.handle == h; }), tb.lists_.end());
        tb.mem_.disposeHandle(h);
    });
    reg("LAddRow", [](PPCToolbox& tb) {
        int16_t count = tb.argI16(0), rowNum = tb.argI16(1);
        PPCList* l = tb.findList(tb.argU32(2));
        if (!l || count <= 0) { tb.retI16(rowNum); return; }
        int16_t ins = std::clamp<int16_t>(rowNum, l->dataBounds.top, l->dataBounds.bottom);
        std::unordered_map<uint32_t, std::vector<uint8_t>> newCells;
        std::unordered_map<uint32_t, bool> newSel;
        for (auto& kv : l->cells) {
            int16_t r = static_cast<int16_t>((kv.first >> 16) & 0xFFFFu);
            int16_t c = static_cast<int16_t>(kv.first & 0xFFFFu);
            if (r >= ins) r = static_cast<int16_t>(r + count);
            newCells[packPoint({r, c})] = std::move(kv.second);
        }
        for (const auto& kv : l->selected) {
            int16_t r = static_cast<int16_t>((kv.first >> 16) & 0xFFFFu);
            int16_t c = static_cast<int16_t>(kv.first & 0xFFFFu);
            if (r >= ins) r = static_cast<int16_t>(r + count);
            newSel[packPoint({r, c})] = kv.second;
        }
        l->cells = std::move(newCells);
        l->selected = std::move(newSel);
        l->dataBounds.bottom = static_cast<int16_t>(l->dataBounds.bottom + count);
        tb.syncListToRam(*l);
        if (l->drawMode) tb.drawList(*l);
        tb.retI16(ins);
    });
    reg("LAddColumn", [](PPCToolbox& tb) {
        int16_t count = tb.argI16(0), colNum = tb.argI16(1);
        PPCList* l = tb.findList(tb.argU32(2));
        if (!l || count <= 0) { tb.retI16(colNum); return; }
        int16_t ins = std::clamp<int16_t>(colNum, l->dataBounds.left, l->dataBounds.right);
        std::unordered_map<uint32_t, std::vector<uint8_t>> newCells;
        std::unordered_map<uint32_t, bool> newSel;
        for (auto& kv : l->cells) {
            int16_t r = static_cast<int16_t>((kv.first >> 16) & 0xFFFFu);
            int16_t c = static_cast<int16_t>(kv.first & 0xFFFFu);
            if (c >= ins) c = static_cast<int16_t>(c + count);
            newCells[packPoint({r, c})] = std::move(kv.second);
        }
        for (const auto& kv : l->selected) {
            int16_t r = static_cast<int16_t>((kv.first >> 16) & 0xFFFFu);
            int16_t c = static_cast<int16_t>(kv.first & 0xFFFFu);
            if (c >= ins) c = static_cast<int16_t>(c + count);
            newSel[packPoint({r, c})] = kv.second;
        }
        l->cells = std::move(newCells);
        l->selected = std::move(newSel);
        l->dataBounds.right = static_cast<int16_t>(l->dataBounds.right + count);
        tb.syncListToRam(*l);
        if (l->drawMode) tb.drawList(*l);
        tb.retI16(ins);
    });
    reg("LDelRow", [](PPCToolbox& tb) {
        int16_t count = tb.argI16(0), rowNum = tb.argI16(1);
        PPCList* l = tb.findList(tb.argU32(2));
        if (!l) return;
        if (count == 0) {
            l->cells.clear(); l->selected.clear();
            l->dataBounds.bottom = l->dataBounds.top;
            l->scrollRow = 0;
        } else if (count > 0 && rowNum >= l->dataBounds.top && rowNum < l->dataBounds.bottom) {
            int16_t rem = std::min<int16_t>(count, static_cast<int16_t>(l->dataBounds.bottom - rowNum));
            std::unordered_map<uint32_t, std::vector<uint8_t>> newCells;
            std::unordered_map<uint32_t, bool> newSel;
            for (auto& kv : l->cells) {
                int16_t r = static_cast<int16_t>((kv.first >> 16) & 0xFFFFu);
                int16_t c = static_cast<int16_t>(kv.first & 0xFFFFu);
                if (r >= rowNum && r < rowNum + rem) continue;
                if (r >= rowNum + rem) r = static_cast<int16_t>(r - rem);
                newCells[packPoint({r, c})] = std::move(kv.second);
            }
            for (const auto& kv : l->selected) {
                int16_t r = static_cast<int16_t>((kv.first >> 16) & 0xFFFFu);
                int16_t c = static_cast<int16_t>(kv.first & 0xFFFFu);
                if (r >= rowNum && r < rowNum + rem) continue;
                if (r >= rowNum + rem) r = static_cast<int16_t>(r - rem);
                newSel[packPoint({r, c})] = kv.second;
            }
            l->cells = std::move(newCells);
            l->selected = std::move(newSel);
            l->dataBounds.bottom = static_cast<int16_t>(l->dataBounds.bottom - rem);
        }
        tb.syncListToRam(*l);
        if (l->drawMode) tb.drawList(*l);
    });
    reg("LDelColumn", [](PPCToolbox& tb) {
        int16_t count = tb.argI16(0), colNum = tb.argI16(1);
        PPCList* l = tb.findList(tb.argU32(2));
        if (!l) return;
        if (count == 0) {
            l->cells.clear(); l->selected.clear();
            l->dataBounds.right = l->dataBounds.left;
            l->scrollCol = 0;
        } else if (count > 0 && colNum >= l->dataBounds.left && colNum < l->dataBounds.right) {
            int16_t rem = std::min<int16_t>(count, static_cast<int16_t>(l->dataBounds.right - colNum));
            std::unordered_map<uint32_t, std::vector<uint8_t>> newCells;
            std::unordered_map<uint32_t, bool> newSel;
            for (auto& kv : l->cells) {
                int16_t r = static_cast<int16_t>((kv.first >> 16) & 0xFFFFu);
                int16_t c = static_cast<int16_t>(kv.first & 0xFFFFu);
                if (c >= colNum && c < colNum + rem) continue;
                if (c >= colNum + rem) c = static_cast<int16_t>(c - rem);
                newCells[packPoint({r, c})] = std::move(kv.second);
            }
            for (const auto& kv : l->selected) {
                int16_t r = static_cast<int16_t>((kv.first >> 16) & 0xFFFFu);
                int16_t c = static_cast<int16_t>(kv.first & 0xFFFFu);
                if (c >= colNum && c < colNum + rem) continue;
                if (c >= colNum + rem) c = static_cast<int16_t>(c - rem);
                newSel[packPoint({r, c})] = kv.second;
            }
            l->cells = std::move(newCells);
            l->selected = std::move(newSel);
            l->dataBounds.right = static_cast<int16_t>(l->dataBounds.right - rem);
        }
        tb.syncListToRam(*l);
        if (l->drawMode) tb.drawList(*l);
    });
    reg("LSetCell", [](PPCToolbox& tb) {
        uint32_t dataPtr = tb.argU32(0); int16_t len = tb.argI16(1);
        uint32_t cellKey = tb.argU32(2);
        if (PPCList* l = tb.findList(tb.argU32(3))) {
            std::vector<uint8_t> d(len > 0 ? static_cast<size_t>(len) : 0u);
            if (len > 0 && dataPtr) tb.mem_.readBytes(dataPtr, d.data(), static_cast<uint32_t>(len));
            l->cells[cellKey] = std::move(d);
            if (l->drawMode) {
                MacPoint cp = unpackPoint(cellKey);
                tb.drawListCell(*l, cp.v, cp.h);
            }
        }
    });
    reg("LGetCell", [](PPCToolbox& tb) {
        uint32_t dataPtr = tb.argU32(0); uint32_t lenPtr = tb.argU32(1);
        uint32_t cellKey = tb.argU32(2);
        int16_t maxLen = lenPtr ? static_cast<int16_t>(tb.mem_.read16(lenPtr)) : 0;
        int16_t outLen = 0;
        if (PPCList* l = tb.findList(tb.argU32(3))) {
            auto it = l->cells.find(cellKey);
            if (it != l->cells.end()) {
                outLen = static_cast<int16_t>(std::min<size_t>(it->second.size(), maxLen > 0 ? static_cast<size_t>(maxLen) : 0u));
                if (outLen > 0 && dataPtr) tb.mem_.writeBytes(dataPtr, it->second.data(), static_cast<uint32_t>(outLen));
            }
        }
        if (lenPtr) tb.mem_.write16(lenPtr, static_cast<uint16_t>(outLen));
    });
    reg("LDraw", [](PPCToolbox& tb) {
        MacPoint cp = unpackPoint(tb.argU32(0));
        if (PPCList* l = tb.findList(tb.argU32(1))) tb.drawListCell(*l, cp.v, cp.h);
    });
    reg("LUpdate", [](PPCToolbox& tb) {
        if (PPCList* l = tb.findList(tb.argU32(1))) tb.drawList(*l);
    });
    reg("LSetSelect", [](PPCToolbox& tb) {
        bool sel = tb.argBool(0); uint32_t cellKey = tb.argU32(1);
        if (PPCList* l = tb.findList(tb.argU32(2))) {
            l->selected[cellKey] = sel;
            if (l->drawMode) {
                MacPoint cp = unpackPoint(cellKey);
                tb.drawListCell(*l, cp.v, cp.h);
            }
        }
    });
    reg("LGetSelect", [](PPCToolbox& tb) {
        bool advance = tb.argBool(0); uint32_t cellPtr = tb.argU32(1);
        PPCList* l = tb.findList(tb.argU32(2));
        if (!l || !cellPtr) { tb.retBool(false); return; }
        MacPoint c = tb.mem_.readPoint(cellPtr);
        if (!advance) {
            auto it = l->selected.find(packPoint(c));
            tb.retBool(it != l->selected.end() && it->second);
            return;
        }
        for (int16_t r = std::max(l->dataBounds.top, c.v); r < l->dataBounds.bottom; ++r) {
            int16_t c0 = (r == c.v) ? std::max(l->dataBounds.left, c.h) : l->dataBounds.left;
            for (int16_t col = c0; col < l->dataBounds.right; ++col) {
                auto it = l->selected.find(packPoint({r, col}));
                if (it != l->selected.end() && it->second) {
                    tb.mem_.writePoint(cellPtr, {r, col});
                    tb.retBool(true);
                    return;
                }
            }
        }
        tb.retBool(false);
    });
    reg("LScroll", [](PPCToolbox& tb) {
        int16_t dCols = tb.argI16(0), dRows = tb.argI16(1);
        if (PPCList* l = tb.findList(tb.argU32(2))) {
            int visRows = std::max(1, l->rView.height() / std::max<int>(1, l->cellSize.v));
            int visCols = std::max(1, l->rView.width()  / std::max<int>(1, l->cellSize.h));
            int maxR = std::max(0, (l->dataBounds.bottom - l->dataBounds.top) - visRows);
            int maxC = std::max(0, (l->dataBounds.right  - l->dataBounds.left) - visCols);
            l->scrollRow = static_cast<int16_t>(std::clamp<int>(l->scrollRow + dRows, 0, maxR));
            l->scrollCol = static_cast<int16_t>(std::clamp<int>(l->scrollCol + dCols, 0, maxC));
            tb.syncListToRam(*l);
            if (l->drawMode) tb.drawList(*l);
        }
    });
    reg("LAutoScroll", [](PPCToolbox& tb) {
        if (PPCList* l = tb.findList(tb.argU32(0))) {
            int visRows = std::max(1, l->rView.height() / std::max<int>(1, l->cellSize.v));
            int visCols = std::max(1, l->rView.width()  / std::max<int>(1, l->cellSize.h));
            for (int16_t r = l->dataBounds.top; r < l->dataBounds.bottom; ++r) {
                for (int16_t c = l->dataBounds.left; c < l->dataBounds.right; ++c) {
                    auto it = l->selected.find(packPoint({r, c}));
                    if (it != l->selected.end() && it->second) {
                        int relR = r - l->dataBounds.top;
                        int relC = c - l->dataBounds.left;
                        if (relR < l->scrollRow) l->scrollRow = static_cast<int16_t>(relR);
                        else if (relR >= l->scrollRow + visRows) l->scrollRow = static_cast<int16_t>(relR - visRows + 1);
                        if (relC < l->scrollCol) l->scrollCol = static_cast<int16_t>(relC);
                        else if (relC >= l->scrollCol + visCols) l->scrollCol = static_cast<int16_t>(relC - visCols + 1);
                        tb.syncListToRam(*l);
                        if (l->drawMode) tb.drawList(*l);
                        return;
                    }
                }
            }
        }
    });
    reg("LCellSize", [](PPCToolbox& tb) {
        MacPoint cs = unpackPoint(tb.argU32(0));
        if (PPCList* l = tb.findList(tb.argU32(1))) {
            if (cs.v > 0) l->cellSize.v = cs.v;
            if (cs.h > 0) l->cellSize.h = cs.h;
            tb.syncListToRam(*l);
            if (l->drawMode) tb.drawList(*l);
        }
    });
    reg("LSize", [](PPCToolbox& tb) {
        int16_t lw = tb.argI16(0), lh = tb.argI16(1);
        if (PPCList* l = tb.findList(tb.argU32(2))) {
            l->rView.right  = static_cast<int16_t>(l->rView.left + std::max<int16_t>(16, lw));
            l->rView.bottom = static_cast<int16_t>(l->rView.top  + std::max<int16_t>(16, lh));
            tb.syncListToRam(*l);
            if (l->drawMode) tb.drawList(*l);
        }
    });
    reg("LSetDrawingMode", [](PPCToolbox& tb) {
        if (PPCList* l = tb.findList(tb.argU32(1))) l->drawMode = tb.argBool(0);
    });
    reg("LDoDraw", handlerTable_["LSetDrawingMode"]);
    reg("LActivate", [](PPCToolbox& tb) {
        if (PPCList* l = tb.findList(tb.argU32(1))) {
            l->active = tb.argBool(0);
            if (l->drawMode) tb.drawList(*l);
        }
    });
    reg("LLastClick", [](PPCToolbox& tb) {
        if (PPCList* l = tb.findList(tb.argU32(0))) { tb.retU32(packPoint({l->lastRow, l->lastCol})); return; }
        tb.retU32(0u);
    });
    reg("LNextCell", [](PPCToolbox& tb) {
        bool hNext = tb.argBool(0), vNext = tb.argBool(1);
        uint32_t cp = tb.argU32(2);
        PPCList* l = tb.findList(tb.argU32(3));
        if (!l || !cp) { tb.retBool(false); return; }
        MacPoint c = tb.mem_.readPoint(cp);
        if (hNext) {
            ++c.h;
            if (c.h >= l->dataBounds.right) {
                if (!vNext) { tb.retBool(false); return; }
                c.h = l->dataBounds.left;
                ++c.v;
            }
        } else if (vNext) {
            ++c.v;
        }
        if (c.v >= l->dataBounds.bottom || c.h >= l->dataBounds.right) { tb.retBool(false); return; }
        tb.mem_.writePoint(cp, c);
        tb.retBool(true);
    });
    reg("LSearch", [](PPCToolbox& tb) {
        uint32_t dataPtr = tb.argU32(0);
        int16_t  dataLen = tb.argI16(1);
        uint32_t searchProc = tb.argU32(2);
        uint32_t cellPtr = tb.argU32(3);
        PPCList* l = tb.findList(tb.argU32(4));
        if (!l || !cellPtr || dataLen < 0) { tb.retBool(false); return; }
        MacPoint start = tb.mem_.readPoint(cellPtr);
        int16_t r0 = std::max<int16_t>(l->dataBounds.top, start.v);
        int16_t c0 = std::max<int16_t>(l->dataBounds.left, start.h);
        uint32_t tv = tb.resolveUPPToTVector(searchProc);
        std::vector<uint8_t> needle(static_cast<size_t>(dataLen));
        if (dataPtr && dataLen > 0) tb.mem_.readBytes(dataPtr, needle.data(), static_cast<uint32_t>(dataLen));
        for (int16_t r = r0; r < l->dataBounds.bottom; ++r) {
            int16_t cs = (r == r0) ? c0 : l->dataBounds.left;
            for (int16_t c = cs; c < l->dataBounds.right; ++c) {
                uint32_t key = (static_cast<uint32_t>(static_cast<uint16_t>(r)) << 16) | static_cast<uint16_t>(c);
                auto it = l->cells.find(key);
                const uint8_t* cData = (it != l->cells.end()) ? it->second.data() : nullptr;
                uint32_t cLen = (it != l->cells.end()) ? static_cast<uint32_t>(it->second.size()) : 0u;
                bool matched = false;
                if (tv) {
                    uint32_t tmpLen = std::max<uint32_t>(1u, cLen);
                    uint32_t tmpBuf = tb.mem_.newPtr(tmpLen, true);
                    if (tmpBuf && cData && cLen > 0u) tb.mem_.writeBytes(tmpBuf, cData, cLen);
                    uint32_t args[4] = {tmpBuf, dataPtr, cLen, static_cast<uint32_t>(dataLen)};
                    int16_t cmp = static_cast<int16_t>(tb.cpu_.callTVector(tv, args, 4u) & 0xFFFFu);
                    if (tmpBuf) tb.mem_.disposePtr(tmpBuf);
                    matched = (cmp == 0);
                } else {
                    matched = (cLen == static_cast<uint32_t>(dataLen)) &&
                              (dataLen == 0 || (cData && std::memcmp(cData, needle.data(), static_cast<size_t>(dataLen)) == 0));
                }
                if (matched) {
                    tb.mem_.writePoint(cellPtr, {r, c});
                    tb.retBool(true);
                    return;
                }
            }
        }
        tb.retBool(false);
    });
    reg("LClick", [](PPCToolbox& tb) {
        MacPoint pt = unpackPoint(tb.argU32(0));
        uint16_t mods = static_cast<uint16_t>(tb.argU32(1) & 0xFFFFu);
        PPCList* l = tb.findList(tb.argU32(2));
        if (!l) { tb.retBool(false); return; }
        // Scrollbar clicks right of rView
        if (l->hasVScroll && pt.h >= l->rView.right && pt.h < l->rView.right + 16 &&
            pt.v >= l->rView.top && pt.v < l->rView.bottom) {
            int visRows = std::max(1, l->rView.height() / std::max<int>(1, l->cellSize.v));
            int maxR = std::max(0, (l->dataBounds.bottom - l->dataBounds.top) - visRows);
            int d = (pt.v < l->rView.top + 16) ? -1 : ((pt.v >= l->rView.bottom - 16) ? 1
                     : ((pt.v < (l->rView.top + l->rView.bottom) / 2) ? -visRows : visRows));
            l->scrollRow = static_cast<int16_t>(std::clamp<int>(l->scrollRow + d, 0, maxR));
            tb.syncListToRam(*l);
            if (l->drawMode) tb.drawList(*l);
            tb.retBool(false);
            return;
        }
        if (!l->rView.contains(pt.h, pt.v)) { tb.retBool(false); return; }
        int16_t r = static_cast<int16_t>(l->dataBounds.top + l->scrollRow +
                                         (pt.v - l->rView.top) / std::max<int16_t>(1, l->cellSize.v));
        int16_t c = static_cast<int16_t>(l->dataBounds.left + l->scrollCol +
                                         (pt.h - l->rView.left) / std::max<int16_t>(1, l->cellSize.h));
        if (r < l->dataBounds.top || r >= l->dataBounds.bottom ||
            c < l->dataBounds.left || c >= l->dataBounds.right) {
            tb.retBool(false);
            return;
        }
        bool isDbl = (r == l->lastRow && c == l->lastCol && l->lastClickTick > 0u &&
                      (tb.ticks_ - l->lastClickTick) <= 24u);
        bool cmdHeld   = (mods & 0x0100u) != 0u;
        bool shiftHeld = (mods & 0x0200u) != 0u;
        uint32_t key = packPoint({r, c});
        if (cmdHeld) {
            l->selected[key] = !l->selected[key];
        } else if (shiftHeld && l->lastRow >= l->dataBounds.top) {
            int16_t r0 = std::min(l->lastRow, r), r1 = std::max(l->lastRow, r);
            int16_t c0 = std::min(l->lastCol, c), c1 = std::max(l->lastCol, c);
            for (int16_t rr = r0; rr <= r1; ++rr) {
                for (int16_t cc = c0; cc <= c1; ++cc) l->selected[packPoint({rr, cc})] = true;
            }
        } else {
            l->selected.clear();
            l->selected[key] = true;
        }
        l->lastRow = r;
        l->lastCol = c;
        l->lastClickTick = tb.ticks_;
        tb.syncListToRam(*l);
        if (l->drawMode) tb.drawList(*l);
        tb.retBool(isDbl);
    });

    // ---- Menu Manager ----
    reg("InitMenus",    [](PPCToolbox& tb) { tb.menus_.clear(); tb.menuBar_.clear(); });
    reg("ClearMenuBar", [](PPCToolbox& tb) { tb.menuBar_.clear(); });
    reg("DrawMenuBar",  [](PPCToolbox& tb) { tb.drawAppMenuBar(); });
    reg("InvalMenuBar", [](PPCToolbox& tb) { tb.drawAppMenuBar(); });
    reg("HiliteMenu",   [](PPCToolbox& tb) {
        tb.hilitedMenuID_ = tb.argI16(0);
        tb.drawAppMenuBar();
    });
    reg("NewMenu", [](PPCToolbox& tb) {
        PPCMenu m;
        m.menuID = tb.argI16(0);
        m.title  = tb.mem_.readPString(tb.argU32(1));
        m.handle = tb.mem_.newHandle(32u, true);
        if (m.handle) tb.mem_.write16(tb.mem_.derefHandle(m.handle), static_cast<uint16_t>(m.menuID));
        tb.menus_.push_back(m);
        tb.retU32(m.handle);
    });
    reg("GetMenu", [](PPCToolbox& tb) {
        int16_t id = tb.argI16(0);
        for (const auto& m : tb.menus_) if (m.menuID == id) { tb.retU32(m.handle); return; }
        PPCMenu m;
        m.menuID = id;
        m.title  = "Menu";
        m.handle = tb.mem_.newHandle(32u, true);
        if (m.handle) tb.mem_.write16(tb.mem_.derefHandle(m.handle), static_cast<uint16_t>(id));
        if (auto* rf = tb.vfs_.appResourceFork()) {
            if (const auto* e = rf->find(fourCC("MENU"), id); e && e->data.size() > 14u) {
                uint8_t tl = e->data[14];
                if (15u + tl <= e->data.size()) {
                    m.title.assign(reinterpret_cast<const char*>(e->data.data() + 15), tl);
                    size_t pos = 15u + tl;
                    while (pos < e->data.size()) {
                        uint8_t il = e->data[pos++];
                        if (il == 0u || pos + il + 4u > e->data.size()) break;
                        PPCMenuItem item;
                        item.text.assign(reinterpret_cast<const char*>(e->data.data() + pos), il);
                        pos += il;
                        pos += 1u; // icon
                        item.cmdKey = static_cast<char>(e->data[pos++]);
                        pos += 2u; // mark + style
                        item.isSeparator = (!item.text.empty() && item.text[0] == '-');
                        m.items.push_back(std::move(item));
                    }
                }
            }
        }
        tb.menus_.push_back(m);
        tb.retU32(m.handle);
    });
    reg("InsertMenu", [](PPCToolbox& tb) {
        uint32_t mh = tb.argU32(0);
        int16_t beforeID = tb.argI16(1);
        if (!mh || beforeID == -1) return; // -1 = hierarchical / popup submenu (not in menu bar!)
        if (std::find(tb.menuBar_.begin(), tb.menuBar_.end(), mh) != tb.menuBar_.end()) return;
        if (beforeID == 0) {
            tb.menuBar_.push_back(mh);
        } else {
            for (size_t i = 0; i < tb.menuBar_.size(); ++i) {
                uint32_t p = tb.mem_.derefHandle(tb.menuBar_[i]);
                if (p && static_cast<int16_t>(tb.mem_.read16(p)) == beforeID) {
                    tb.menuBar_.insert(tb.menuBar_.begin() + static_cast<ptrdiff_t>(i), mh);
                    return;
                }
            }
            tb.menuBar_.push_back(mh);
        }
    });
    reg("DeleteMenu", [](PPCToolbox& tb) {
        int16_t id = tb.argI16(0);
        tb.menuBar_.erase(std::remove_if(tb.menuBar_.begin(), tb.menuBar_.end(), [&](uint32_t mh) {
            uint32_t p = tb.mem_.derefHandle(mh);
            return p && static_cast<int16_t>(tb.mem_.read16(p)) == id;
        }), tb.menuBar_.end());
    });
    reg("AppendMenu",   [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        std::string s = tb.mem_.readPString(tb.argU32(1));
        if (auto* m = tb.findMenuByHandle(h)) {
            // Classic Mac AppendMenu splits semicolon-delimited items & parses /cmd, (disabled, -sep
            size_t pos = 0;
            while (pos < s.size()) {
                size_t semi = s.find(';', pos);
                std::string tok = (semi == std::string::npos) ? s.substr(pos) : s.substr(pos, semi - pos);
                pos = (semi == std::string::npos) ? s.size() : semi + 1u;
                if (tok.empty()) continue;
                PPCMenuItem it;
                if (tok[0] == '(') {
                    it.enabled = false;
                    tok.erase(0, 1);
                }
                size_t slash = tok.find('/');
                if (slash != std::string::npos && slash + 1u < tok.size()) {
                    it.cmdKey = tok[slash + 1u];
                    tok.erase(slash, 2u);
                }
                it.text = tok;
                it.isSeparator = (!it.text.empty() && it.text[0] == '-');
                m->items.push_back(std::move(it));
            }
        }
    });
    reg("AppendResMenu", [](PPCToolbox& tb) {
        if (auto* m = tb.findMenuByHandle(tb.argU32(0))) {
            tb.appendResMenuItems(*m, tb.argU32(1), static_cast<int16_t>(m->items.size()));
        }
    });
    reg("AddResMenu", handlerTable_["AppendResMenu"]);
    reg("InsertResMenu", [](PPCToolbox& tb) {
        if (auto* m = tb.findMenuByHandle(tb.argU32(0))) {
            tb.appendResMenuItems(*m, tb.argU32(1), tb.argI16(2));
        }
    });
    reg("GetNewMBar", [](PPCToolbox& tb) {
        int16_t id = tb.argI16(0);
        uint32_t h = tb.mem_.newHandle(64u, true);
        if (auto* rf = tb.vfs_.appResourceFork()) {
            if (const auto* e = rf->find(fourCC("MBAR"), id); e && e->data.size() >= 2u) {
                int count = (e->data[0] << 8) | e->data[1];
                tb.menuBar_.clear();
                for (int i = 0; i < count && static_cast<size_t>(2 + i * 2 + 1) < e->data.size(); ++i) {
                    int16_t mid = static_cast<int16_t>((e->data[2 + i * 2] << 8) | e->data[3 + i * 2]);
                    // Reuse GetMenu logic via direct load
                    uint32_t mh = 0;
                    for (const auto& m : tb.menus_) if (m.menuID == mid) { mh = m.handle; break; }
                    if (!mh) {
                        PPCMenu m; m.menuID = mid; m.title = "Menu";
                        m.handle = tb.mem_.newHandle(32u, true);
                        if (m.handle) tb.mem_.write16(tb.mem_.derefHandle(m.handle), static_cast<uint16_t>(mid));
                        if (const auto* me = rf->find(fourCC("MENU"), mid); me && me->data.size() > 14u) {
                            uint8_t tl = me->data[14];
                            if (15u + tl <= me->data.size()) {
                                m.title.assign(reinterpret_cast<const char*>(me->data.data() + 15), tl);
                                size_t pos = 15u + tl;
                                while (pos < me->data.size()) {
                                    uint8_t il = me->data[pos++];
                                    if (il == 0u || pos + il + 4u > me->data.size()) break;
                                    PPCMenuItem item;
                                    item.text.assign(reinterpret_cast<const char*>(me->data.data() + pos), il);
                                    pos += il + 1u;
                                    item.cmdKey = static_cast<char>(me->data[pos++]);
                                    pos += 2u;
                                    item.isSeparator = (!item.text.empty() && item.text[0] == '-');
                                    m.items.push_back(std::move(item));
                                }
                            }
                        }
                        mh = m.handle;
                        tb.menus_.push_back(std::move(m));
                    }
                    if (mh) tb.menuBar_.push_back(mh);
                }
            }
        }
        tb.retU32(h);
    });
    reg("SetMenuBar",   [](PPCToolbox&) {});
    reg("GetMenuBar",   [](PPCToolbox& tb) { tb.retU32(tb.mem_.newHandle(16u, true)); });
    reg("GetMenuHandle",[](PPCToolbox& tb) {
        int16_t id = tb.argI16(0);
        for (const auto& m : tb.menus_) if (m.menuID == id) { tb.retU32(m.handle); return; }
        tb.retU32(0u);
    });
    reg("GetMHandle",   handlerTable_["GetMenuHandle"]);
    reg("MenuSelect",   [](PPCToolbox& tb) { tb.handleMenuSelect(); });
    reg("MenuKey", [](PPCToolbox& tb) {
        char ch = static_cast<char>(std::toupper(static_cast<unsigned char>(tb.argU32(0) & 0xFFu)));
        for (uint32_t mh : tb.menuBar_) {
            for (const auto& m : tb.menus_) {
                if (m.handle != mh) continue;
                for (size_t i = 0; i < m.items.size(); ++i) {
                    if (m.items[i].enabled && m.items[i].cmdKey &&
                        std::toupper(static_cast<unsigned char>(m.items[i].cmdKey)) == ch) {
                        tb.hilitedMenuID_ = m.menuID;
                        tb.drawAppMenuBar();
                        tb.retU32((static_cast<uint32_t>(static_cast<uint16_t>(m.menuID)) << 16) |
                                   static_cast<uint32_t>(i + 1));
                        return;
                    }
                }
            }
        }
        tb.retU32(0u);
    });
    reg("EnableItem",   [](PPCToolbox& tb) {
        if (auto* m = tb.findMenuByHandle(tb.argU32(0))) {
            int16_t idx = tb.argI16(1);
            if (idx == 0) { for (auto& it : m->items) it.enabled = true; }
            else if (idx >= 1 && static_cast<size_t>(idx) <= m->items.size()) m->items[static_cast<size_t>(idx - 1)].enabled = true;
        }
    });
    reg("DisableItem",  [](PPCToolbox& tb) {
        if (auto* m = tb.findMenuByHandle(tb.argU32(0))) {
            int16_t idx = tb.argI16(1);
            if (idx == 0) { for (auto& it : m->items) it.enabled = false; }
            else if (idx >= 1 && static_cast<size_t>(idx) <= m->items.size()) m->items[static_cast<size_t>(idx - 1)].enabled = false;
        }
    });
    reg("CheckItem",    [](PPCToolbox& tb) {
        if (auto* m = tb.findMenuByHandle(tb.argU32(0))) {
            int16_t idx = tb.argI16(1);
            bool chk = tb.argBool(2);
            if (idx >= 1 && static_cast<size_t>(idx) <= m->items.size()) {
                m->items[static_cast<size_t>(idx - 1)].checked = chk;
                m->items[static_cast<size_t>(idx - 1)].markChar = chk ? 0x12u : 0u;
            }
        }
    });
    reg("EnableMenuItem",  handlerTable_["EnableItem"]);
    reg("DisableMenuItem", handlerTable_["DisableItem"]);
    reg("CheckMenuItem",   handlerTable_["CheckItem"]);
    reg("CountMItems",  [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        for (const auto& m : tb.menus_) if (m.handle == h) { tb.retI16(static_cast<int16_t>(m.items.size())); return; }
        tb.retI16(0);
    });
    reg("CountMenuItems", handlerTable_["CountMItems"]);

    // ---- Events, Time, Process, Gestalt, Fixed-Point ----
    reg("WaitNextEvent", [](PPCToolbox& tb) {
        bool got = tb.nextEventInternal(tb.argU16(0), tb.argU32(1), true);
        uint32_t sleep = tb.argU32(2);
        tb.idleInEventLoop_ = !got;
        if (got && tb.breakOnEvent_) {
            tb.breakOnEventHit_ = true;
            tb.cpu_.yieldRequested = true;
        } else if (!got && (sleep > 0u || ++tb.consecutiveNullEvents_ >= 4)) {
            tb.cpu_.yieldRequested = true;
        }
        tb.retBool(got);
    });
    reg("GetNextEvent", [](PPCToolbox& tb) {
        bool got = tb.nextEventInternal(tb.argU16(0), tb.argU32(1), true);
        tb.idleInEventLoop_ = !got;
        if (got && tb.breakOnEvent_) {
            tb.breakOnEventHit_ = true;
            tb.cpu_.yieldRequested = true;
        } else if (!got && ++tb.consecutiveNullEvents_ >= 8) {
            tb.cpu_.yieldRequested = true;
        }
        tb.retBool(got);
    });
    reg("EventAvail", [](PPCToolbox& tb) { tb.retBool(tb.nextEventInternal(tb.argU16(0), tb.argU32(1), false)); });
    reg("FlushEvents", [](PPCToolbox& tb) { tb.events_.clear(); });
    reg("PostEvent", [](PPCToolbox& tb) {
        PPCEvent e; e.what = tb.argU16(0); e.message = tb.argU32(1); e.when = tb.ticks_; e.where = tb.mousePos_;
        tb.events_.push_back(e);
        tb.retI16(0);
    });
    reg("GetMouse",   [](PPCToolbox& tb) {
        uint32_t ptPtr = tb.argU32(0);
        if (!ptPtr) return;
        MacPoint p = tb.mousePos_;
        if (tb.currentPort_) {
            MacRect b = tb.cqd_.getPortBounds(tb.currentPort_);
            p.h = static_cast<int16_t>(p.h + b.left);
            p.v = static_cast<int16_t>(p.v + b.top);
        }
        tb.mem_.writePoint(ptPtr, p);
    });
    reg("Button",       [](PPCToolbox& tb) { tb.retBool(tb.mouseBtnDown_); });
    reg("StillDown",    [](PPCToolbox& tb) { tb.retBool(tb.mouseBtnDown_); });
    reg("WaitMouseUp",  [](PPCToolbox& tb) { tb.retBool(tb.mouseBtnDown_); });
    reg("GetKeys",      [](PPCToolbox& tb) { if (tb.argU32(0)) tb.mem_.writeBytes(tb.argU32(0), tb.keyMap_.data(), 16u); });
    reg("TickCount",    [](PPCToolbox& tb) {
        auto elapsedUs = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - tb.launchTime_).count();
        uint32_t wallTicks = static_cast<uint32_t>(std::max<int64_t>(0, elapsedUs) * 60LL / 1000000LL);
        uint32_t t = std::max(tb.ticks_, wallTicks);
        tb.mem_.write32(lm::Ticks, t);
        tb.retU32(t);
    });
    reg("Delay",        [](PPCToolbox& tb) {
        uint32_t numTicks = tb.argU32(0);
        tb.ticks_ += numTicks;
        tb.mem_.write32(lm::Ticks, tb.ticks_);
        if (tb.argU32(1)) tb.mem_.write32(tb.argU32(1), tb.ticks_);
    });
    reg("Microseconds", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        auto elapsedUs = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - tb.launchTime_).count();
        uint64_t us = static_cast<uint64_t>(std::max<int64_t>(1, elapsedUs));
        if (p) { tb.mem_.write32(p, static_cast<uint32_t>(us >> 32)); tb.mem_.write32(p + 4u, static_cast<uint32_t>(us)); }
    });
    reg("GetDateTime", [](PPCToolbox& tb) {
        if (tb.argU32(0)) tb.mem_.write32(tb.argU32(0), static_cast<uint32_t>(std::time(nullptr)) + 2082844800u);
    });
    reg("GetDblTime",  [](PPCToolbox& tb) { tb.retU32(30u); });
    reg("GetCaretTime",[](PPCToolbox& tb) { tb.retU32(30u); });
    reg("SystemTask",  [](PPCToolbox&) {});
    reg("SystemClick", [](PPCToolbox&) {});
    reg("SystemEdit",  [](PPCToolbox& tb) { tb.retBool(false); });
    reg("ExitToShell", [](PPCToolbox& tb) {
        tb.appRunning_ = false;
        tb.cpu_.halted = true;
        if (tb.onExitToShell) tb.onExitToShell();
    });
    reg("SysBeep", [](PPCToolbox& tb) { if (tb.audio_) tb.audio_->playBeep(); });
    reg("InitFonts",   [](PPCToolbox&) {});
    reg("GetFNum",     [](PPCToolbox& tb) { if (tb.argU32(1)) tb.mem_.write16(tb.argU32(1), FONT_CHICAGO); });
    reg("GetFontName", [](PPCToolbox& tb) { if (tb.argU32(1)) tb.mem_.writePString(tb.argU32(1), "Chicago"); });
    reg("RealFont",    [](PPCToolbox& tb) { tb.retBool(true); });
    reg("SetFractEnable", [](PPCToolbox&) {});
    reg("Gestalt", [](PPCToolbox& tb) {
        uint32_t sel = tb.argU32(0);
        uint32_t out = tb.argU32(1);
        int32_t val = 0;
        int16_t err = 0;
        if      (sel == fourCC("sysv")) val = 0x0755;       // System 7.5.5
        else if (sel == fourCC("sysa")) val = 2;            // gestaltPowerPC
        else if (sel == fourCC("cput")) val = 0x0104;       // PowerPC 604 (known to 1994+ apps!)
        else if (sel == fourCC("proc")) val = 3;            // 68020 nominal
        else if (sel == fourCC("mmu ")) val = 4;            // Integral MMU
        else if (sel == fourCC("romv")) val = 0x077D;       // Power Macintosh ROM $077D
        else if (sel == fourCC("rom ")) val = 3 * 1024 * 1024; // 3072 KB PowerMac ROM
        else if (sel == fourCC("qd  ") || sel == fourCC("qdrw")) val = 0x0230; // 32-bit Color QD 1.3
        else if (sel == fourCC("qdrv")) val = 0x0230;
        else if (sel == fourCC("fold")) val = 1;            // FindFolder present
        else if (sel == fourCC("snd ")) val = 0x0000003F;   // Stereo/16-bit/SoundMgr 3
        else if (sel == fourCC("aevt")) val = 1;            // AppleEvents
        else if (sel == fourCC("alis")) val = 1;
        else if (sel == fourCC("fpu ")) val = 0;            // PPC native FP
        else if (sel == fourCC("os  ")) val = 0x00000007;   // TempMem + ProcessMgr
        else if (sel == fourCC("cfma")) val = 1;            // CFM present
        else if (sel == fourCC("vm  ")) val = 0;
        else if (sel == fourCC("ram ")) val = static_cast<int32_t>(RAM_SIZE);
        else if (sel == fourCC("lram")) val = static_cast<int32_t>(RAM_SIZE);
        else if (sel == fourCC("mach")) val = 65;           // Power Macintosh 8100/80
        else if (sel == fourCC("qtim")) val = 0x02508000;   // QuickTime 2.5
        else if (sel == fourCC("appr")) val = 0x00000001;   // Appearance Mgr
        else if (sel == fourCC("addr")) val = 0x00000007;   // 32-bit clean addressing
        else if (sel == fourCC("tmgr")) val = 3;            // Extended Time Manager
        else if (sel == fourCC("fndr")) val = 0x0000000F;   // System 7.5 Finder
        else if (sel == fourCC("evnt")) val = 1;            // AppleEvents/HighLevelEvents
        else if (sel == fourCC("font")) val = 1;            // TrueType/Outline fonts
        else if (sel == fourCC("te  ")) val = 5;            // TextEdit 5
        else if (sel == fourCC("scri")) val = 1;            // Roman Script Manager
        else if (sel == fourCC("sdev")) val = 1;            // Control Strip Manager
        else if (sel == fourCC("dply")) val = 0x00000200;   // Display Manager 2.0
        else if (sel == fourCC("exmn")) val = 1;            // Extensions Manager
        else if (sel == fourCC("drag")) val = 1;            // Drag Manager
        else if (sel == fourCC("nav ")) val = 0x02008000;   // Navigation Services 2.0
        else if (sel == fourCC("thds")) val = 0x00000003;   // Threads Manager (cooperative)
        else if (sel == fourCC("ttsc")) val = 0x00000001;   // Speech Manager
        else if (sel == fourCC("help")) val = 0x00000001;   // Balloon Help Manager
        else if (sel == fourCC("otan")) val = 0x01110000;   // Open Transport 1.1.1 (TCP/IP + AppleTalk)
        else err = -5551; // gestaltUndefSelectorErr
        if (out && err == 0) tb.mem_.write32(out, static_cast<uint32_t>(val));
        tb.retI16(err);
    });
    reg("Debugger", [](PPCToolbox&) {});
    reg("DebugStr", [](PPCToolbox&) {});
    reg("NumToString", [](PPCToolbox& tb) {
        tb.mem_.writePString(tb.argU32(1), std::to_string(tb.argI32(0)));
    });
    reg("StringToNum", [](PPCToolbox& tb) {
        std::string s = tb.mem_.readPString(tb.argU32(0));
        if (tb.argU32(1)) tb.mem_.write32(tb.argU32(1), static_cast<uint32_t>(std::strtol(s.c_str(), nullptr, 10)));
    });
    reg("FixMul", [](PPCToolbox& tb) {
        int64_t p = (int64_t(tb.argI32(0)) * int64_t(tb.argI32(1))) >> 16;
        tb.retI32(static_cast<int32_t>(p));
    });
    reg("FixDiv", [](PPCToolbox& tb) {
        int32_t a = tb.argI32(0), b = tb.argI32(1);
        tb.retI32(b ? static_cast<int32_t>((int64_t(a) << 16) / b) : (a >= 0 ? INT32_MAX : INT32_MIN));
    });
    reg("FixRatio", [](PPCToolbox& tb) {
        int16_t n = tb.argI16(0), d = tb.argI16(1);
        tb.retI32(d ? static_cast<int32_t>((int64_t(n) << 16) / d) : 0);
    });
    reg("FixRound", [](PPCToolbox& tb) { tb.retI16(static_cast<int16_t>((tb.argI32(0) + 0x8000) >> 16)); });
    reg("Long2Fix", [](PPCToolbox& tb) { tb.retI32(tb.argI32(0) << 16); });
    reg("Fix2Long", [](PPCToolbox& tb) { tb.retI32(tb.argI32(0) >> 16); });
    // ---- Process Manager ----
    reg("GetCurrentProcess", [](PPCToolbox& tb) {
        uint32_t psn = tb.argU32(0);
        if (psn) { tb.mem_.write32(psn, 0u); tb.mem_.write32(psn + 4u, 2u); }
        tb.retI16(0);
    });
    reg("GetNextProcess", [](PPCToolbox& tb) {
        uint32_t psn = tb.argU32(0);
        if (!psn) { tb.retI16(-50); return; }
        uint32_t hi = tb.mem_.read32(psn), lo = tb.mem_.read32(psn + 4u);
        if (hi == 0u && lo == 0u) { tb.mem_.write32(psn + 4u, 1u); tb.retI16(0); return; } // Finder
        if (hi == 0u && lo == 1u) { tb.mem_.write32(psn + 4u, 2u); tb.retI16(0); return; } // Current PPC App
        tb.retI16(-600); // procNotFound
    });
    reg("GetProcessInformation", [](PPCToolbox& tb) {
        uint32_t psn = tb.argU32(0), info = tb.argU32(1);
        if (!psn || !info) { tb.retI16(-50); return; }
        uint32_t lo = tb.mem_.read32(psn + 4u);
        if (lo != 1u && lo != 2u) { tb.retI16(-600); return; }
        bool isFinder = (lo == 1u);
        std::string pname = isFinder ? "Finder" : (tb.appName_.empty() ? "PPCApp" : tb.appName_);
        uint32_t namePtr = tb.mem_.read32(info + 4u);
        if (namePtr) tb.mem_.writePString(namePtr, pname, 31);
        tb.mem_.write32(info + 8u,  0u);                                    // processNumber.highLongOfPSN
        tb.mem_.write32(info + 12u, lo);                                    // processNumber.lowLongOfPSN
        tb.mem_.write32(info + 16u, isFinder ? fourCC("FNDR") : fourCC("APPL"));
        tb.mem_.write32(info + 20u, isFinder ? fourCC("MACS") : fourCC("PPC!"));
        tb.mem_.write32(info + 24u, 0x00005880u);                           // processMode
        tb.mem_.write32(info + 28u, 0x00040000u);                           // processLocation
        tb.mem_.write32(info + 32u, 4u * 1024u * 1024u);                    // processSize
        tb.mem_.write32(info + 36u, tb.mem_.freeMem());                     // processFreeMem
        tb.mem_.write32(info + 40u, 0u);                                    // processLauncher.hi
        tb.mem_.write32(info + 44u, 1u);                                    // processLauncher.lo
        tb.mem_.write32(info + 48u, 1u);                                    // processLaunchDate
        tb.mem_.write32(info + 52u, tb.ticks_);                             // processActiveTime
        tb.retI16(0);
    });
    reg("SameProcess", [](PPCToolbox& tb) {
        uint32_t p1 = tb.argU32(0), p2 = tb.argU32(1), out = tb.argU32(2);
        bool same = (tb.mem_.read32(p1) == tb.mem_.read32(p2) && tb.mem_.read32(p1 + 4u) == tb.mem_.read32(p2 + 4u));
        if (out) tb.mem_.write8(out, same ? 1u : 0u);
        tb.retI16(0);
    });
    reg("SetFrontProcess", [](PPCToolbox& tb) { tb.retI16(0); });
    reg("WakeUpProcess",   [](PPCToolbox& tb) { tb.retI16(0); });
    reg("GetFrontProcess", [](PPCToolbox& tb) {
        uint32_t psn = tb.argU32(0);
        if (psn) { tb.mem_.write32(psn, 0u); tb.mem_.write32(psn + 4u, 2u); }
        tb.retI16(0);
    });

    // ---- Color Picker (ColorPickerLib / InterfaceLib) ----
    reg("GetColor", [](PPCToolbox& tb) {
        // Boolean GetColor(Point where, ConstStr255Param prompt, const RGBColor* inColor, RGBColor* outColor)
        uint32_t inC = tb.argU32(2), outC = tb.argU32(3);
        if (outC) {
            MacRGB16 rgb = inC ? readMacRGB(tb.mem_, inC) : MacRGB16{0x3333u, 0x6666u, 0xCCCCu};
            writeMacRGB(tb.mem_, outC, rgb);
        }
        tb.retBool(true);
    });
    reg("Fix2SmallFract", [](PPCToolbox& tb) {
        int32_t f = tb.argI32(0);
        uint16_t sf = (f <= 0) ? 0u : (f >= 0x10000) ? 0xFFFFu : static_cast<uint16_t>(f);
        tb.retU32(sf);
    });
    reg("SmallFract2Fix", [](PPCToolbox& tb) {
        tb.retU32(static_cast<uint32_t>(tb.argU16(0)));
    });
    reg("CMY2RGB", [](PPCToolbox& tb) {
        uint32_t cPtr = tb.argU32(0), rPtr = tb.argU32(1);
        if (cPtr && rPtr) {
            tb.mem_.write16(rPtr + 0u, static_cast<uint16_t>(65535u - tb.mem_.read16(cPtr + 0u)));
            tb.mem_.write16(rPtr + 2u, static_cast<uint16_t>(65535u - tb.mem_.read16(cPtr + 2u)));
            tb.mem_.write16(rPtr + 4u, static_cast<uint16_t>(65535u - tb.mem_.read16(cPtr + 4u)));
        }
    });
    reg("RGB2CMY", [](PPCToolbox& tb) {
        uint32_t rPtr = tb.argU32(0), cPtr = tb.argU32(1);
        if (rPtr && cPtr) {
            tb.mem_.write16(cPtr + 0u, static_cast<uint16_t>(65535u - tb.mem_.read16(rPtr + 0u)));
            tb.mem_.write16(cPtr + 2u, static_cast<uint16_t>(65535u - tb.mem_.read16(rPtr + 2u)));
            tb.mem_.write16(cPtr + 4u, static_cast<uint16_t>(65535u - tb.mem_.read16(rPtr + 4u)));
        }
    });
    reg("HSV2RGB", [](PPCToolbox& tb) {
        uint32_t hPtr = tb.argU32(0), rPtr = tb.argU32(1);
        if (!hPtr || !rPtr) return;
        auto toU = [](uint16_t v) { return static_cast<double>(v) / 65535.0; };
        auto fromU = [](double v) { return static_cast<uint16_t>(std::lround(std::clamp(v, 0.0, 1.0) * 65535.0)); };
        double h = toU(tb.mem_.read16(hPtr + 0u)) * 6.0;
        double s = toU(tb.mem_.read16(hPtr + 2u));
        double v = toU(tb.mem_.read16(hPtr + 4u));
        int hi = static_cast<int>(std::floor(h)) % 6;
        double f = h - std::floor(h);
        double p = v * (1.0 - s), q = v * (1.0 - f * s), t = v * (1.0 - (1.0 - f) * s);
        double rr = v, gg = t, bb = p;
        if (hi == 1) { rr = q; gg = v; bb = p; }
        else if (hi == 2) { rr = p; gg = v; bb = t; }
        else if (hi == 3) { rr = p; gg = q; bb = v; }
        else if (hi == 4) { rr = t; gg = p; bb = v; }
        else if (hi == 5) { rr = v; gg = p; bb = q; }
        tb.mem_.write16(rPtr + 0u, fromU(rr));
        tb.mem_.write16(rPtr + 2u, fromU(gg));
        tb.mem_.write16(rPtr + 4u, fromU(bb));
    });
    reg("RGB2HSV", [](PPCToolbox& tb) {
        uint32_t rPtr = tb.argU32(0), hPtr = tb.argU32(1);
        if (!rPtr || !hPtr) return;
        auto toU = [](uint16_t v) { return static_cast<double>(v) / 65535.0; };
        auto fromU = [](double v) { return static_cast<uint16_t>(std::lround(std::clamp(v, 0.0, 1.0) * 65535.0)); };
        double r = toU(tb.mem_.read16(rPtr + 0u)), g = toU(tb.mem_.read16(rPtr + 2u)), b = toU(tb.mem_.read16(rPtr + 4u));
        double mx = std::max({r, g, b}), mn = std::min({r, g, b}), d = mx - mn, h = 0.0;
        if (d > 1e-9) {
            if (mx == r) h = std::fmod((g - b) / d + 6.0, 6.0) / 6.0;
            else if (mx == g) h = ((b - r) / d + 2.0) / 6.0;
            else h = ((r - g) / d + 4.0) / 6.0;
        }
        tb.mem_.write16(hPtr + 0u, fromU(h));
        tb.mem_.write16(hPtr + 2u, fromU(mx > 1e-9 ? d / mx : 0.0));
        tb.mem_.write16(hPtr + 4u, fromU(mx));
    });
    reg("HSL2RGB", [](PPCToolbox& tb) {
        uint32_t hPtr = tb.argU32(0), rPtr = tb.argU32(1);
        if (!hPtr || !rPtr) return;
        auto toU = [](uint16_t v) { return static_cast<double>(v) / 65535.0; };
        auto fromU = [](double v) { return static_cast<uint16_t>(std::lround(std::clamp(v, 0.0, 1.0) * 65535.0)); };
        auto hue2rgb = [](double p, double q, double t) {
            if (t < 0.0) t += 1.0;
            if (t > 1.0) t -= 1.0;
            if (t < 1.0 / 6.0) return p + (q - p) * 6.0 * t;
            if (t < 0.5) return q;
            if (t < 2.0 / 3.0) return p + (q - p) * (2.0 / 3.0 - t) * 6.0;
            return p;
        };
        double h = toU(tb.mem_.read16(hPtr + 0u)), s = toU(tb.mem_.read16(hPtr + 2u)), l = toU(tb.mem_.read16(hPtr + 4u));
        double rr = l, gg = l, bb = l;
        if (s > 1e-9) {
            double q = (l < 0.5) ? (l * (1.0 + s)) : (l + s - l * s);
            double p = 2.0 * l - q;
            rr = hue2rgb(p, q, h + 1.0 / 3.0);
            gg = hue2rgb(p, q, h);
            bb = hue2rgb(p, q, h - 1.0 / 3.0);
        }
        tb.mem_.write16(rPtr + 0u, fromU(rr));
        tb.mem_.write16(rPtr + 2u, fromU(gg));
        tb.mem_.write16(rPtr + 4u, fromU(bb));
    });
    reg("RGB2HSL", [](PPCToolbox& tb) {
        uint32_t rPtr = tb.argU32(0), hPtr = tb.argU32(1);
        if (!rPtr || !hPtr) return;
        auto toU = [](uint16_t v) { return static_cast<double>(v) / 65535.0; };
        auto fromU = [](double v) { return static_cast<uint16_t>(std::lround(std::clamp(v, 0.0, 1.0) * 65535.0)); };
        double r = toU(tb.mem_.read16(rPtr + 0u)), g = toU(tb.mem_.read16(rPtr + 2u)), b = toU(tb.mem_.read16(rPtr + 4u));
        double mx = std::max({r, g, b}), mn = std::min({r, g, b}), l = (mx + mn) * 0.5, d = mx - mn;
        double h = 0.0, s = 0.0;
        if (d > 1e-9) {
            s = (l > 0.5) ? (d / (2.0 - mx - mn)) : (d / (mx + mn));
            if (mx == r) h = std::fmod((g - b) / d + 6.0, 6.0) / 6.0;
            else if (mx == g) h = ((b - r) / d + 2.0) / 6.0;
            else h = ((r - g) / d + 4.0) / 6.0;
        }
        tb.mem_.write16(hPtr + 0u, fromU(h));
        tb.mem_.write16(hPtr + 2u, fromU(s));
        tb.mem_.write16(hPtr + 4u, fromU(l));
    });

    // ---- Drag Manager ----
    reg("NewDrag", [](PPCToolbox& tb) {
        uint32_t outRef = tb.argU32(0);
        uint32_t ref = tb.nextDragRef_++;
        PPCDrag d; d.ref = ref; d.mouse = tb.mousePos_; d.modifiers = static_cast<int16_t>(tb.curModifiers_);
        tb.drags_[ref] = std::move(d);
        if (outRef) tb.mem_.write32(outRef, ref);
        tb.retI16(0);
    });
    reg("DisposeDrag", [](PPCToolbox& tb) {
        tb.drags_.erase(tb.argU32(0));
        tb.retI16(0);
    });
    reg("AddDragItemFlavor", [](PPCToolbox& tb) {
        auto it = tb.drags_.find(tb.argU32(0));
        if (it == tb.drags_.end()) { tb.retI16(-1850); return; } // badDragRefErr
        uint32_t itemRef = tb.argU32(1), flavorType = tb.argU32(2), dataPtr = tb.argU32(3), dataSz = tb.argU32(4), flags = tb.argU32(5);
        PPCDragItem* item = nullptr;
        for (auto& existing : it->second.items) if (existing.itemRef == itemRef) { item = &existing; break; }
        if (!item) { it->second.items.push_back({itemRef, {}, {}}); item = &it->second.items.back(); }
        PPCDragFlavor fl; fl.type = flavorType; fl.flags = flags;
        if (dataPtr && dataSz > 0u) {
            fl.data.resize(dataSz);
            tb.mem_.readBytes(dataPtr, fl.data.data(), dataSz);
        }
        item->flavors.push_back(std::move(fl));
        tb.retI16(0);
    });
    reg("CountDragItems", [](PPCToolbox& tb) {
        auto it = tb.drags_.find(tb.argU32(0));
        if (it == tb.drags_.end()) { tb.retI16(-1850); return; }
        if (tb.argU32(1)) tb.mem_.write16(tb.argU32(1), static_cast<uint16_t>(it->second.items.size()));
        tb.retI16(0);
    });
    reg("GetDragItemReferenceNumber", [](PPCToolbox& tb) {
        auto it = tb.drags_.find(tb.argU32(0));
        uint16_t idx = tb.argU16(1);
        if (it == tb.drags_.end() || idx < 1u || idx > it->second.items.size()) { tb.retI16(-1852); return; }
        if (tb.argU32(2)) tb.mem_.write32(tb.argU32(2), it->second.items[idx - 1u].itemRef);
        tb.retI16(0);
    });
    reg("GetFlavorDataSize", [](PPCToolbox& tb) {
        auto it = tb.drags_.find(tb.argU32(0));
        if (it == tb.drags_.end()) { tb.retI16(-1850); return; }
        uint32_t itemRef = tb.argU32(1), fType = tb.argU32(2), outSz = tb.argU32(3);
        for (const auto& item : it->second.items) {
            if (item.itemRef != itemRef) continue;
            for (const auto& fl : item.flavors) {
                if (fl.type == fType) {
                    if (outSz) tb.mem_.write32(outSz, static_cast<uint32_t>(fl.data.size()));
                    tb.retI16(0);
                    return;
                }
            }
        }
        tb.retI16(-1853); // badDragFlavorErr
    });
    reg("GetFlavorData", [](PPCToolbox& tb) {
        auto it = tb.drags_.find(tb.argU32(0));
        if (it == tb.drags_.end()) { tb.retI16(-1850); return; }
        uint32_t itemRef = tb.argU32(1), fType = tb.argU32(2), dstPtr = tb.argU32(3), szPtr = tb.argU32(4), off = tb.argU32(5);
        for (const auto& item : it->second.items) {
            if (item.itemRef != itemRef) continue;
            for (const auto& fl : item.flavors) {
                if (fl.type == fType) {
                    uint32_t req = szPtr ? tb.mem_.read32(szPtr) : 0u;
                    uint32_t avail = (off < fl.data.size()) ? static_cast<uint32_t>(fl.data.size() - off) : 0u;
                    uint32_t n = std::min(req, avail);
                    if (dstPtr && n > 0u) tb.mem_.writeBytes(dstPtr, fl.data.data() + off, n);
                    if (szPtr) tb.mem_.write32(szPtr, n);
                    tb.retI16(0);
                    return;
                }
            }
        }
        tb.retI16(-1853);
    });
    reg("GetFlavorFlags", [](PPCToolbox& tb) {
        auto it = tb.drags_.find(tb.argU32(0));
        if (it == tb.drags_.end()) { tb.retI16(-1850); return; }
        uint32_t itemRef = tb.argU32(1), fType = tb.argU32(2), outF = tb.argU32(3);
        for (const auto& item : it->second.items) {
            if (item.itemRef != itemRef) continue;
            for (const auto& fl : item.flavors) {
                if (fl.type == fType) {
                    if (outF) tb.mem_.write32(outF, fl.flags);
                    tb.retI16(0);
                    return;
                }
            }
        }
        tb.retI16(-1853);
    });
    reg("SetDragItemBounds", [](PPCToolbox& tb) {
        auto it = tb.drags_.find(tb.argU32(0));
        if (it == tb.drags_.end()) { tb.retI16(-1850); return; }
        uint32_t itemRef = tb.argU32(1);
        for (auto& item : it->second.items) {
            if (item.itemRef == itemRef) { item.bounds = tb.mem_.readRect(tb.argU32(2)); tb.retI16(0); return; }
        }
        tb.retI16(-1852);
    });
    reg("GetDragMouse", [](PPCToolbox& tb) {
        auto it = tb.drags_.find(tb.argU32(0));
        MacPoint pt = (it != tb.drags_.end()) ? it->second.mouse : tb.mousePos_;
        if (tb.argU32(1)) tb.mem_.writePoint(tb.argU32(1), pt);
        if (tb.argU32(2)) tb.mem_.writePoint(tb.argU32(2), pt);
        tb.retI16(0);
    });
    reg("GetDragModifiers", [](PPCToolbox& tb) {
        auto it = tb.drags_.find(tb.argU32(0));
        int16_t m = (it != tb.drags_.end()) ? it->second.modifiers : static_cast<int16_t>(tb.curModifiers_);
        if (tb.argU32(1)) tb.mem_.write16(tb.argU32(1), static_cast<uint16_t>(m));
        if (tb.argU32(2)) tb.mem_.write16(tb.argU32(2), static_cast<uint16_t>(m));
        if (tb.argU32(3)) tb.mem_.write16(tb.argU32(3), static_cast<uint16_t>(m));
        tb.retI16(0);
    });
    reg("InstallTrackingHandler", [](PPCToolbox& tb) {
        tb.dragTrackHandlers_.push_back({tb.argU32(0), tb.argU32(1), tb.argU32(2)});
        tb.retI16(0);
    });
    reg("InstallReceiveHandler", [](PPCToolbox& tb) {
        tb.dragReceiveHandlers_.push_back({tb.argU32(0), tb.argU32(1), tb.argU32(2)});
        tb.retI16(0);
    });
    reg("RemoveTrackingHandler", [](PPCToolbox& tb) {
        uint32_t u = tb.argU32(0), w = tb.argU32(1);
        tb.dragTrackHandlers_.erase(std::remove_if(tb.dragTrackHandlers_.begin(), tb.dragTrackHandlers_.end(),
            [u, w](const PPCDragHandlerEntry& e) { return e.upp == u && e.winPtr == w; }), tb.dragTrackHandlers_.end());
        tb.retI16(0);
    });
    reg("RemoveReceiveHandler", [](PPCToolbox& tb) {
        uint32_t u = tb.argU32(0), w = tb.argU32(1);
        tb.dragReceiveHandlers_.erase(std::remove_if(tb.dragReceiveHandlers_.begin(), tb.dragReceiveHandlers_.end(),
            [u, w](const PPCDragHandlerEntry& e) { return e.upp == u && e.winPtr == w; }), tb.dragReceiveHandlers_.end());
        tb.retI16(0);
    });
    reg("TrackDrag", [](PPCToolbox& tb) {
        uint32_t dragRef = tb.argU32(0);
        auto it = tb.drags_.find(dragRef);
        if (it == tb.drags_.end()) { tb.retI16(-1850); return; }
        it->second.mouse = tb.mousePos_;
        uint32_t targetWin = 0u;
        for (auto wit = tb.windows_.rbegin(); wit != tb.windows_.rend(); ++wit) {
            if (wit->visible && wit->contentRect.contains(tb.mousePos_.h, tb.mousePos_.v)) { targetWin = wit->ptr; break; }
        }
        if (!targetWin && !tb.windows_.empty()) targetWin = tb.windows_.back().ptr;
        // Invoke matching tracking handlers (kDragTrackingEnterWindow=2, InWindow=3, LeaveWindow=4)
        for (const auto& h : tb.dragTrackHandlers_) {
            if (h.winPtr != 0u && h.winPtr != targetWin) continue;
            uint32_t tv = tb.resolveUPPToTVector(h.upp);
            if (!tv) continue;
            uint32_t a1[4] = {2u, targetWin, h.refCon, dragRef}; tb.cpu_.callTVector(tv, a1, 4u);
            uint32_t a2[4] = {3u, targetWin, h.refCon, dragRef}; tb.cpu_.callTVector(tv, a2, 4u);
            uint32_t a3[4] = {4u, targetWin, h.refCon, dragRef}; tb.cpu_.callTVector(tv, a3, 4u);
        }
        // Invoke matching receive handlers on drop!
        int16_t err = 0;
        for (const auto& h : tb.dragReceiveHandlers_) {
            if (h.winPtr != 0u && h.winPtr != targetWin) continue;
            uint32_t tv = tb.resolveUPPToTVector(h.upp);
            if (!tv) continue;
            uint32_t a[3] = {targetWin, h.refCon, dragRef};
            err = static_cast<int16_t>(tb.cpu_.callTVector(tv, a, 3u));
        }
        tb.retI16(err);
    });

    // ---- Resource Manager (backed by MacVFS!) ----
    reg("CurResFile",     [](PPCToolbox& tb) { tb.retI16(tb.vfs_.curResFile()); });
    reg("HomeResFile",    [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        if (tb.isSystemFallbackHandle(h)) { tb.sysResErrClear_ = true; tb.retI16(1); return; } // System Resource File refNum = 1
        tb.retI16(tb.vfs_.homeResFile(h, &tb.mem_));
    });
    reg("UseResFile",     [](PPCToolbox& tb) { tb.vfs_.useResFile(tb.argI16(0), &tb.mem_); });
    reg("OpenResFile",    [](PPCToolbox& tb) { tb.retI16(tb.vfs_.openResFile(tb.mem_.readPString(tb.argU32(0)), &tb.mem_)); });
    reg("OpenRFPerm",     [](PPCToolbox& tb) { tb.retI16(tb.vfs_.openRFPerm(tb.mem_.readPString(tb.argU32(0)), tb.argI16(1), static_cast<int8_t>(tb.argI32(2)), &tb.mem_)); });
    reg("HOpenResFile",   [](PPCToolbox& tb) { tb.retI16(tb.vfs_.hOpenResFile(tb.argI16(0), tb.argI32(1), tb.mem_.readPString(tb.argU32(2)), static_cast<int8_t>(tb.argI32(3)), &tb.mem_)); });
    reg("FSpOpenResFile", [](PPCToolbox& tb) {
        uint32_t spec = tb.argU32(0);
        tb.retI16(tb.vfs_.hOpenResFile(static_cast<int16_t>(tb.mem_.read16(spec)),
                  static_cast<int32_t>(tb.mem_.read32(spec + 2u)),
                  tb.mem_.readPString(spec + 6u), static_cast<int8_t>(tb.argI32(1)), &tb.mem_));
    });
    reg("CloseResFile",   [](PPCToolbox& tb) { tb.vfs_.closeResFile(tb.argI16(0), &tb.mem_); });
    reg("UpdateResFile",  [](PPCToolbox& tb) { tb.vfs_.updateResFile(tb.argI16(0), &tb.mem_); });
    reg("CreateResFile",  [](PPCToolbox& tb) { tb.vfs_.createResFile(tb.mem_.readPString(tb.argU32(0)), &tb.mem_); });
    reg("HCreateResFile", [](PPCToolbox& tb) { tb.vfs_.hCreateResFile(tb.argI16(0), tb.argI32(1), tb.mem_.readPString(tb.argU32(2)), &tb.mem_); });
    reg("GetResInfo", [](PPCToolbox& tb) {
        int16_t id = 0; uint32_t type = 0; std::string name;
        if (tb.vfs_.getResInfo(tb.argU32(0), id, type, name, &tb.mem_)) {
            if (tb.argU32(1)) tb.mem_.write16(tb.argU32(1), static_cast<uint16_t>(id));
            if (tb.argU32(2)) tb.mem_.write32(tb.argU32(2), type);
            if (tb.argU32(3)) tb.mem_.writePString(tb.argU32(3), name);
        }
    });
    reg("SetResInfo", [](PPCToolbox& tb) {
        tb.vfs_.setResInfo(tb.argU32(0), tb.argI16(1), tb.mem_.readPString(tb.argU32(2)), &tb.mem_);
    });
    reg("GetResource",    [](PPCToolbox& tb) {
        tb.sysResErrClear_ = false;
        uint32_t type = tb.argU32(0); int16_t id = tb.argI16(1);
        uint32_t h = tb.vfs_.loadResourceHandle(tb.mem_, type, id, false, tb.resLoadEnabled_);
        if (!h) h = tb.loadSystemFallbackResource(type, id);
        tb.retU32(h);
    });
    reg("Get1Resource",   [](PPCToolbox& tb) {
        tb.sysResErrClear_ = false;
        uint32_t type = tb.argU32(0); int16_t id = tb.argI16(1);
        uint32_t h = tb.vfs_.loadResourceHandle(tb.mem_, type, id, true, tb.resLoadEnabled_);
        if (!h && tb.vfs_.curResFile() == 1) h = tb.loadSystemFallbackResource(type, id);
        tb.retU32(h);
    });
    reg("GetNamedResource",  [](PPCToolbox& tb) { tb.sysResErrClear_ = false; tb.retU32(tb.vfs_.loadNamedResourceHandle(tb.mem_, tb.argU32(0), tb.mem_.readPString(tb.argU32(1)), false, tb.resLoadEnabled_)); });
    reg("Get1NamedResource", [](PPCToolbox& tb) { tb.sysResErrClear_ = false; tb.retU32(tb.vfs_.loadNamedResourceHandle(tb.mem_, tb.argU32(0), tb.mem_.readPString(tb.argU32(1)), true, tb.resLoadEnabled_)); });
    reg("CountResources", [](PPCToolbox& tb) { tb.retI16(tb.vfs_.countResources(tb.argU32(0), false)); });
    reg("Count1Resources",[](PPCToolbox& tb) { tb.retI16(tb.vfs_.countResources(tb.argU32(0), true)); });
    reg("GetIndResource", [](PPCToolbox& tb) { tb.retU32(tb.vfs_.getIndResourceHandle(tb.mem_, tb.argU32(0), tb.argI16(1), false, tb.resLoadEnabled_)); });
    reg("Get1IndResource",[](PPCToolbox& tb) { tb.retU32(tb.vfs_.getIndResourceHandle(tb.mem_, tb.argU32(0), tb.argI16(1), true, tb.resLoadEnabled_)); });
    reg("LoadResource",   [](PPCToolbox& tb) { tb.vfs_.loadResource(tb.mem_, tb.argU32(0)); });
    reg("ReleaseResource",[](PPCToolbox& tb) { tb.vfs_.releaseResource(tb.mem_, tb.argU32(0)); });
    reg("DetachResource", [](PPCToolbox& tb) { tb.vfs_.detachResource(tb.mem_, tb.argU32(0)); });
    reg("ChangedResource",[](PPCToolbox& tb) { tb.vfs_.changedResource(tb.mem_, tb.argU32(0)); });
    reg("WriteResource",  [](PPCToolbox& tb) { tb.vfs_.writeResource(tb.mem_, tb.argU32(0)); });
    reg("AddResource",    [](PPCToolbox& tb) { tb.vfs_.addResource(tb.mem_, tb.argU32(0), tb.argU32(1), tb.argI16(2), tb.mem_.readPString(tb.argU32(3))); });
    reg("RemoveResource", [](PPCToolbox& tb) { tb.vfs_.rmveResource(tb.mem_, tb.argU32(0)); });
    reg("RmveResource",   [](PPCToolbox& tb) { tb.vfs_.rmveResource(tb.mem_, tb.argU32(0)); });
    reg("GetResourceSizeOnDisk", [](PPCToolbox& tb) { tb.retI32(tb.vfs_.sizeResource(tb.mem_, tb.argU32(0))); });
    reg("SizeResource",   [](PPCToolbox& tb) { tb.retI32(tb.vfs_.sizeResource(tb.mem_, tb.argU32(0))); });
    reg("SetResLoad",     [](PPCToolbox& tb) { tb.resLoadEnabled_ = tb.argBool(0); });
    reg("ResError",       [](PPCToolbox& tb) {
        tb.retI16(tb.sysResErrClear_ ? 0 : tb.vfs_.resError());
    });
    reg("UniqueID",       [](PPCToolbox& tb) { tb.sysResErrClear_ = false; tb.retI16(tb.vfs_.uniqueID(tb.argU32(0), false)); });
    reg("Unique1ID",      [](PPCToolbox& tb) { tb.sysResErrClear_ = false; tb.retI16(tb.vfs_.uniqueID(tb.argU32(0), true)); });
    reg("GetString",      [](PPCToolbox& tb) {
        int16_t id = tb.argI16(0);
        tb.sysResErrClear_ = false;
        uint32_t h = tb.vfs_.loadResourceHandle(tb.mem_, fourCC("STR "), id, false, true);
        if (!h && id == -16096) { // Classic Mac System 7 Owner Name ('STR ' -16096)
            if (!tb.sysOwnerNameHandle_) {
                const std::string owner = "ClassicMac User";
                tb.sysOwnerNameHandle_ = tb.mem_.newHandle(static_cast<uint32_t>(owner.size() + 2u), true);
                if (tb.sysOwnerNameHandle_) tb.mem_.writePString(tb.mem_.derefHandle(tb.sysOwnerNameHandle_), owner);
            }
            h = tb.sysOwnerNameHandle_;
            tb.sysResErrClear_ = true;
        }
        tb.retU32(h);
    });
    reg("GetIndString",   [](PPCToolbox& tb) {
        uint32_t outStr = tb.argU32(0); int16_t listID = tb.argI16(1), idx = tb.argI16(2);
        std::string found;
        if (auto* rf = tb.vfs_.appResourceFork()) {
            if (const auto* e = rf->find(fourCC("STR#"), listID); e && e->data.size() >= 2u) {
                int count = (e->data[0] << 8) | e->data[1];
                size_t pos = 2u;
                for (int i = 1; i <= count && pos < e->data.size(); ++i) {
                    uint8_t sl = e->data[pos++];
                    if (pos + sl > e->data.size()) break;
                    if (i == idx) { found.assign(reinterpret_cast<const char*>(e->data.data() + pos), sl); break; }
                    pos += sl;
                }
            }
        }
        // System 7 machine name resource (kMachineNameStrID = -16395)
        if (found.empty() && listID == -16395) {
            switch (idx) {
                case 65:  found = "Power Macintosh 8100/80"; break;
                case 67:  found = "Power Macintosh 6100/60"; break;
                case 75:  found = "Power Macintosh 7100/66"; break;
                case 68:  found = "Power Macintosh 8500";    break;
                case 512: found = "Power Macintosh 9500";    break;
                default:  found = "Power Macintosh";         break;
            }
        }
        if (outStr) tb.mem_.writePString(outStr, found);
    });

    // ---- Controls, Dialogs, TextEdit, Scrap ----
    reg("NewControl", [](PPCToolbox& tb) {
        PPCControl c;
        c.windowPtr = tb.argU32(0);
        c.rect      = tb.mem_.readRect(tb.argU32(1));
        c.title     = tb.mem_.readPString(tb.argU32(2));
        c.visible   = tb.argBool(3);
        c.value     = tb.argI16(4);
        c.minVal    = tb.argI16(5);
        c.maxVal    = tb.argI16(6);
        c.procID    = tb.argI16(7);
        c.refCon    = tb.argU32(8);
        if (isPopupMenuControl(c)) {
            // popupMenuProc: initial min = menu ID, max = title width; value/min/max become the item range
            int16_t menuID = c.minVal;
            c.popupTitleWidth = std::max<int16_t>(0, c.maxVal);
            if (c.popupTitleWidth == 0 && !c.title.empty())
                c.popupTitleWidth = static_cast<int16_t>(BitmapFonts::stringWidth(FONT_CHICAGO, c.title, 0) + 8);
            uint32_t menuH = 0;
            for (const auto& m : tb.menus_) if (m.menuID == menuID) { menuH = m.handle; break; }
            if (!menuH) {
                uint32_t savedR3 = tb.cpu_.gpr[3];
                tb.cpu_.gpr[3] = static_cast<uint32_t>(static_cast<int32_t>(menuID));
                tb.handlerTable_["GetMenu"](tb);
                menuH = tb.cpu_.gpr[3];
                tb.cpu_.gpr[3] = savedR3;
            }
            c.popupMenuH = menuH;
            const PPCMenu* pm = tb.findMenuByHandle(menuH);
            c.minVal = 1;
            c.maxVal = static_cast<int16_t>(std::max<size_t>(1u, pm ? pm->items.size() : 1u));
            c.value  = 1;
        }
        c.handle    = tb.mem_.newHandle(48u, true);
        if (c.handle) {
            uint32_t p = tb.mem_.derefHandle(c.handle);
            tb.mem_.write32(p + 4u, c.windowPtr);
            tb.mem_.writeRect(p + 8u, c.rect);
            tb.mem_.write16(p + 20u, static_cast<uint16_t>(c.value));
            tb.mem_.write16(p + 22u, static_cast<uint16_t>(c.minVal));
            tb.mem_.write16(p + 24u, static_cast<uint16_t>(c.maxVal));
            tb.mem_.write32(p + 32u, c.refCon);
        }
        tb.controls_.push_back(c);
        if (c.visible) tb.drawControl(c);
        tb.retU32(c.handle);
    });
    reg("DisposeControl", [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        tb.controls_.erase(std::remove_if(tb.controls_.begin(), tb.controls_.end(),
            [h](const PPCControl& c) { return c.handle == h; }), tb.controls_.end());
        tb.mem_.disposeHandle(h);
    });
    reg("DrawControls", [](PPCToolbox& tb) {
        uint32_t w = tb.argU32(0);
        for (const auto& c : tb.controls_) if (c.windowPtr == w) tb.drawControl(c);
    });
    reg("Draw1Control", [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        for (const auto& c : tb.controls_) if (c.handle == h) tb.drawControl(c);
    });
    reg("TrackControl", [](PPCToolbox& tb) { tb.handleTrackControl(); });
    // Appearance-era popup accessors (GetControlPopupMenuHandle / ID)
    reg("GetControlPopupMenuHandle", [](PPCToolbox& tb) {
        PPCControl* c = tb.findControlByHandle(tb.argU32(0));
        tb.retU32(c ? c->popupMenuH : 0u);
    });
    reg("GetControlPopupMenuID", [](PPCToolbox& tb) {
        PPCControl* c = tb.findControlByHandle(tb.argU32(0));
        const PPCMenu* m = c ? tb.findMenuByHandle(c->popupMenuH) : nullptr;
        tb.retI16(m ? m->menuID : 0);
    });
    reg("SetControlPopupMenuHandle", [](PPCToolbox& tb) {
        if (PPCControl* c = tb.findControlByHandle(tb.argU32(0))) {
            c->popupMenuH = tb.argU32(1);
            const PPCMenu* m = tb.findMenuByHandle(c->popupMenuH);
            c->minVal = 1;
            c->maxVal = static_cast<int16_t>(std::max<size_t>(1u, m ? m->items.size() : 1u));
            c->value  = static_cast<int16_t>(std::clamp<int>(c->value, 1, c->maxVal));
            tb.syncControlRecordToRam(*c);
            tb.drawControl(*c);
        }
    });
    reg("HandleControlClick", [](PPCToolbox& tb) { tb.handleTrackControl(); });
    reg("GetControlValue", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) { tb.retI16(c->value); return; }
        tb.retI16(0);
    });
    reg("GetCtlValue", handlerTable_["GetControlValue"]);
    reg("SetControlValue", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) {
            c->value = static_cast<int16_t>(std::clamp<int>(tb.argI16(1), c->minVal, c->maxVal));
            tb.syncControlRecordToRam(*c);
            tb.drawControl(*c);
        }
    });
    reg("SetCtlValue", handlerTable_["SetControlValue"]);
    reg("GetControlMinimum", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) { tb.retI16(c->minVal); return; }
        tb.retI16(0);
    });
    reg("GetCtlMin", handlerTable_["GetControlMinimum"]);
    reg("SetControlMinimum", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) {
            c->minVal = tb.argI16(1);
            if (c->value < c->minVal) c->value = c->minVal;
            tb.syncControlRecordToRam(*c);
            tb.drawControl(*c);
        }
    });
    reg("SetCtlMin", handlerTable_["SetControlMinimum"]);
    reg("HiliteControl", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) {
            c->hilite = static_cast<uint8_t>(tb.argU32(1));
            tb.syncControlRecordToRam(*c);
            tb.drawControl(*c);
        }
    });
    reg("ShowControl", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) {
            c->visible = true;
            tb.syncControlRecordToRam(*c);
            tb.drawControl(*c);
        }
    });
    reg("HideControl", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) {
            c->visible = false;
            tb.syncControlRecordToRam(*c);
        }
    });
    reg("GetControlMaximum", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) { tb.retI16(c->maxVal); return; }
        tb.retI16(1);
    });
    reg("GetCtlMax", handlerTable_["GetControlMaximum"]);
    reg("SetControlMaximum", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) {
            c->maxVal = tb.argI16(1);
            if (c->value > c->maxVal) c->value = c->maxVal;
            tb.syncControlRecordToRam(*c);
            tb.drawControl(*c);
        }
    });
    reg("SetCtlMax", handlerTable_["SetControlMaximum"]);
    reg("SetControlAction", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) {
            c->actionProc = tb.argU32(1);
            tb.syncControlRecordToRam(*c);
        }
    });
    reg("GetControlAction", [](PPCToolbox& tb) {
        auto* c = tb.findControlByHandle(tb.argU32(0));
        tb.retU32(c ? c->actionProc : 0u);
    });
    reg("MoveControl", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) {
            int16_t x = tb.argI16(1), y = tb.argI16(2);
            int16_t w = static_cast<int16_t>(c->rect.width()), ht = static_cast<int16_t>(c->rect.height());
            c->rect = {y, x, static_cast<int16_t>(y + ht), static_cast<int16_t>(x + w)};
            tb.syncControlRecordToRam(*c);
        }
    });
    reg("SizeControl", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) {
            int16_t w = tb.argI16(1), ht = tb.argI16(2);
            c->rect.right = static_cast<int16_t>(c->rect.left + w);
            c->rect.bottom = static_cast<int16_t>(c->rect.top + ht);
            tb.syncControlRecordToRam(*c);
        }
    });
    reg("SetControlTitle", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) {
            c->title = tb.mem_.readPString(tb.argU32(1));
            tb.drawControl(*c);
        }
    });
    reg("GetControlTitle", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) {
            if (tb.argU32(1)) tb.mem_.writePString(tb.argU32(1), c->title);
        }
    });
    reg("GetControlReference", [](PPCToolbox& tb) {
        auto* c = tb.findControlByHandle(tb.argU32(0));
        tb.retU32(c ? c->refCon : 0u);
    });
    reg("SetControlReference", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) {
            c->refCon = tb.argU32(1);
            tb.syncControlRecordToRam(*c);
        }
    });
    reg("TestControl", [](PPCToolbox& tb) {
        auto* c = tb.findControlByHandle(tb.argU32(0));
        tb.retI16(c ? tb.hitTestControlPart(*c, unpackPoint(tb.argU32(1))) : 0);
    });
    reg("FindControl", [](PPCToolbox& tb) {
        MacPoint pt = unpackPoint(tb.argU32(0)); uint32_t win = tb.argU32(1); uint32_t outH = tb.argU32(2);
        if (outH) tb.mem_.write32(outH, 0u);
        for (auto it = tb.controls_.rbegin(); it != tb.controls_.rend(); ++it) {
            if (it->windowPtr != win) continue;
            int16_t part = tb.hitTestControlPart(*it, pt);
            if (part != 0) {
                if (outH) tb.mem_.write32(outH, it->handle);
                tb.retI16(part);
                return;
            }
        }
        tb.retI16(0);
    });

    reg("InitDialogs", [](PPCToolbox&) {});
    reg("NewDialog", [](PPCToolbox& tb) {
        tb.retU32(tb.createDialogInternal(tb.argU32(0), tb.mem_.readRect(tb.argU32(1)),
                  tb.mem_.readPString(tb.argU32(2)), tb.argBool(3), tb.argI16(4),
                  tb.argBool(6), tb.argU32(7), tb.argU32(8), nullptr));
    });
    reg("NewColorDialog", handlerTable_["NewDialog"]);
    reg("GetNewDialog", [](PPCToolbox& tb) {
        int16_t id = tb.argI16(0); uint32_t storage = tb.argU32(1);
        MacRect bounds = {80, 100, 260, 420}; int16_t procID = 1; bool vis = true, goAway = false;
        uint32_t refCon = 0; int16_t ditlID = id; std::string title;
        const std::vector<uint8_t>* rawDitl = nullptr;
        if (auto* rf = tb.vfs_.appResourceFork()) {
            if (const auto* e = rf->find(fourCC("DLOG"), id); e && e->data.size() >= 20u) {
                const uint8_t* d = e->data.data();
                bounds = {static_cast<int16_t>((d[0]<<8)|d[1]), static_cast<int16_t>((d[2]<<8)|d[3]),
                          static_cast<int16_t>((d[4]<<8)|d[5]), static_cast<int16_t>((d[6]<<8)|d[7])};
                procID = static_cast<int16_t>((d[8]<<8)|d[9]);
                vis = d[10] != 0; goAway = d[12] != 0;
                ditlID = static_cast<int16_t>((d[18]<<8)|d[19]);
            }
            if (const auto* de = rf->find(fourCC("DITL"), ditlID)) rawDitl = &de->data;
        }
        tb.retU32(tb.createDialogInternal(storage, bounds, title, vis, procID, goAway, refCon, 0u, rawDitl));
    });
    reg("DisposeDialog", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        tb.dialogs_.erase(std::remove_if(tb.dialogs_.begin(), tb.dialogs_.end(),
            [p](const PPCDialog& d) { return d.ptr == p; }), tb.dialogs_.end());
        tb.windows_.erase(std::remove_if(tb.windows_.begin(), tb.windows_.end(),
            [p](const PPCWindow& w) { return w.ptr == p; }), tb.windows_.end());
        tb.mem_.disposePtr(p);
        tb.drawAppChrome();
    });
    reg("CloseDialog", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        tb.dialogs_.erase(std::remove_if(tb.dialogs_.begin(), tb.dialogs_.end(),
            [p](const PPCDialog& d) { return d.ptr == p; }), tb.dialogs_.end());
        tb.windows_.erase(std::remove_if(tb.windows_.begin(), tb.windows_.end(),
            [p](const PPCWindow& w) { return w.ptr == p; }), tb.windows_.end());
        tb.drawAppChrome();
    });
    reg("DrawDialog",   [](PPCToolbox& tb) { tb.drawDialog(tb.argU32(0)); });
    reg("UpdateDialog", [](PPCToolbox& tb) { tb.drawDialog(tb.argU32(0)); });
    reg("ModalDialog", [](PPCToolbox& tb) {
        uint32_t filterUPP = tb.argU32(0);
        uint32_t itemHitPtr = tb.argU32(1);
        uint32_t dlgPtr = tb.dialogs_.empty() ? tb.currentPort_ : tb.dialogs_.back().ptr;
        PPCDialog* d = tb.findDialog(dlgPtr);
        int16_t hitItem = (d && d->defaultItem > 0) ? d->defaultItem : 1;
        uint32_t evtBuf = tb.mem_.newPtr(20u, true);
        uint32_t itemOut = evtBuf + 16u;
        tb.mem_.write16(itemOut, static_cast<uint16_t>(hitItem));
        tb.nextEventInternal(0xFFFFu, evtBuf, true);
        bool handled = false;
        uint32_t filterTVec = tb.resolveUPPToTVector(filterUPP);
        if (filterTVec) {
            uint32_t cbArgs[3] = {dlgPtr, evtBuf, itemOut};
            handled = ((tb.cpu_.callTVector(filterTVec, cbArgs, 3u) & 0xFFu) != 0u);
        }
        if (!handled) {
            handled = tb.runStdDialogFilter(dlgPtr, evtBuf, itemOut);
        }
        if (handled) hitItem = static_cast<int16_t>(tb.mem_.read16(itemOut));
        tb.mem_.disposePtr(evtBuf);
        if (itemHitPtr) tb.mem_.write16(itemHitPtr, static_cast<uint16_t>(hitItem));
    });
    reg("__StdFilterProc", [](PPCToolbox& tb) {
        tb.retBool(tb.runStdDialogFilter(tb.argU32(0), tb.argU32(1), tb.argU32(2)));
    });
    reg("CountDITL", [](PPCToolbox& tb) {
        auto* d = tb.findDialog(tb.argU32(0));
        tb.retI16(d ? static_cast<int16_t>(d->items.size()) : 0);
    });
    reg("ShortenDITL", [](PPCToolbox& tb) {
        auto* d = tb.findDialog(tb.argU32(0));
        int16_t n = tb.argI16(1);
        if (!d || n <= 0) return;
        size_t removeCount = std::min(d->items.size(), static_cast<size_t>(n));
        for (size_t i = 0; i < removeCount; ++i) {
            const auto& it = d->items.back();
            if (it.handle) {
                tb.controls_.erase(std::remove_if(tb.controls_.begin(), tb.controls_.end(),
                    [h = it.handle](const PPCControl& c) { return c.handle == h; }), tb.controls_.end());
            }
            d->items.pop_back();
        }
        if (d->visible) tb.drawDialog(d->ptr);
    });
    reg("AppendDITL", [](PPCToolbox& tb) {
        auto* d = tb.findDialog(tb.argU32(0));
        uint32_t ditlH = tb.argU32(1);
        int16_t method = tb.argI16(2);
        if (!d || !ditlH) return;
        uint32_t sz = tb.mem_.getHandleSize(ditlH);
        uint32_t p  = tb.mem_.derefHandle(ditlH);
        if (!p || sz < 2u) return;
        std::vector<uint8_t> raw(sz);
        tb.mem_.readBytes(p, raw.data(), sz);
        int16_t dx = 0, dy = 0;
        if (method == 1) { // appendDITLRight
            dx = d->bounds.width();
        } else if (method == 2) { // appendDITLBottom
            dy = d->bounds.height();
        } else if (method < 0) { // relative to item (-method)
            size_t refIdx = static_cast<size_t>(-method - 1);
            if (refIdx < d->items.size()) {
                dx = d->items[refIdx].box.left;
                dy = d->items[refIdx].box.top;
            }
        }
        MacRect added{0, 0, 0, 0};
        tb.parseDitlItemsAppend(*d, raw.data(), raw.size(), dx, dy, &added);
        if (method == 1 && added.right > d->bounds.width()) {
            tb.sizeWindowInternal(d->ptr, static_cast<int16_t>(added.right + 8), d->bounds.height(), false);
        } else if (method == 2 && added.bottom > d->bounds.height()) {
            tb.sizeWindowInternal(d->ptr, d->bounds.width(), static_cast<int16_t>(added.bottom + 8), false);
        }
        if (d->visible) tb.drawDialog(d->ptr);
    });
    reg("GetStdFilterProc", [](PPCToolbox& tb) {
        uint32_t outPtr = tb.argU32(0);
        if (!tb.stdFilterTVec_) {
            tb.registerImportStub("InterfaceLib", "__StdFilterProc", nullptr, &tb.stdFilterTVec_);
        }
        if (outPtr) tb.mem_.write32(outPtr, tb.stdFilterTVec_);
        tb.retI16(0);
    });
    reg("SetDialogDefaultItem", [](PPCToolbox& tb) {
        auto* d = tb.findDialog(tb.argU32(0));
        if (!d) { tb.retI16(-50); return; } // paramErr
        d->defaultItem = tb.argI16(1);
        if (d->visible) tb.drawDialog(d->ptr);
        tb.retI16(0);
    });
    reg("SetDialogCancelItem", [](PPCToolbox& tb) {
        auto* d = tb.findDialog(tb.argU32(0));
        if (!d) { tb.retI16(-50); return; }
        d->cancelItem = tb.argI16(1);
        tb.retI16(0);
    });
    reg("SetDialogTracksCursor", [](PPCToolbox& tb) {
        auto* d = tb.findDialog(tb.argU32(0));
        if (!d) { tb.retI16(-50); return; }
        d->tracksCursor = tb.argBool(1);
        tb.retI16(0);
    });
    reg("Alert",        [](PPCToolbox& tb) { tb.retI16(1); });
    reg("StopAlert",    [](PPCToolbox& tb) { tb.retI16(1); });
    reg("NoteAlert",    [](PPCToolbox& tb) { tb.retI16(1); });
    reg("CautionAlert", [](PPCToolbox& tb) { tb.retI16(1); });
    reg("ParamText", [](PPCToolbox& tb) {
        for (uint32_t i = 0; i < 4u; ++i) {
            uint32_t p = tb.argU32(i);
            if (p) tb.paramText_[i] = tb.mem_.readPString(p);
        }
    });
    reg("GetDialogItem", [](PPCToolbox& tb) {
        auto* d = tb.findDialog(tb.argU32(0));
        int16_t idx = tb.argI16(1);
        if (d && idx >= 1 && static_cast<size_t>(idx) <= d->items.size()) {
            const auto& it = d->items[static_cast<size_t>(idx - 1)];
            if (tb.argU32(2)) tb.mem_.write16(tb.argU32(2), static_cast<uint16_t>(it.itemType));
            if (tb.argU32(3)) tb.mem_.write32(tb.argU32(3), it.handle);
            if (tb.argU32(4)) tb.mem_.writeRect(tb.argU32(4), it.box);
        }
    });
    reg("GetDItem", handlerTable_["GetDialogItem"]);
    reg("SetDialogItem", [](PPCToolbox& tb) {
        auto* d = tb.findDialog(tb.argU32(0));
        int16_t idx = tb.argI16(1);
        if (d && idx >= 1 && static_cast<size_t>(idx) <= d->items.size()) {
            auto& it = d->items[static_cast<size_t>(idx - 1)];
            it.itemType = tb.argI16(2);
            it.handle   = tb.argU32(3);
            if (tb.argU32(4)) it.box = tb.mem_.readRect(tb.argU32(4));
        }
    });
    reg("SetDItem", handlerTable_["SetDialogItem"]);
    reg("GetDialogItemText", [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0), out = tb.argU32(1);
        std::string txt;
        if (h) {
            bool matched = false;
            for (const auto& d : tb.dialogs_) {
                for (const auto& it : d.items) {
                    if (it.handle == h) { txt = it.text; matched = true; break; }
                }
                if (matched) break;
            }
            if (!matched) {
                uint32_t sz = tb.mem_.getHandleSize(h), p = tb.mem_.derefHandle(h);
                if (p && sz > 0u && sz <= 255u) {
                    txt.resize(sz);
                    tb.mem_.readBytes(p, &txt[0], sz);
                }
            }
        }
        if (out) tb.mem_.writePString(out, txt);
    });
    reg("SetDialogItemText", [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0); std::string txt = tb.mem_.readPString(tb.argU32(1));
        if (!h) return;
        for (auto& d : tb.dialogs_) {
            for (auto& it : d.items) {
                if (it.handle == h) { it.text = txt; break; }
            }
        }
        tb.mem_.setHandleSize(h, static_cast<uint32_t>(txt.size()));
        uint32_t p = tb.mem_.derefHandle(h);
        if (p && !txt.empty()) tb.mem_.writeBytes(p, txt.data(), static_cast<uint32_t>(txt.size()));
    });
    reg("SelectDialogItemText", [](PPCToolbox&) {});

    // ---- Full PowerPC TextEdit Manager ----
    reg("TEInit",     [](PPCToolbox&) {});
    reg("TENew",      [](PPCToolbox& tb) {
        PPCTERec te;
        te.destRect   = tb.mem_.readRect(tb.argU32(0));
        te.viewRect   = tb.mem_.readRect(tb.argU32(1));
        te.inPort     = tb.currentPort_;
        te.txFont     = tb.qd_.state().txFont;
        te.txSize     = tb.qd_.state().txSize > 0 ? tb.qd_.state().txSize : 12;
        te.txFace     = tb.qd_.state().txFace;
        te.fontAscent = static_cast<int16_t>(BitmapFonts::fontAscent(te.txFont));
        te.lineHeight = static_cast<int16_t>(std::max(12, BitmapFonts::lineHeight(te.txFont) + 2));
        te.handle     = tb.mem_.newHandle(104u, true);
        te.hText      = tb.mem_.newHandle(0u, true);
        te.lineStarts = {0};
        tb.teSyncToRam(te);
        tb.teRecs_.push_back(std::move(te));
        tb.retU32(tb.teRecs_.back().handle);
    });
    // Styled TextEdit: TENew + per-character style runs seeded from the port's text style
    reg("TEStyleNew", [](PPCToolbox& tb) {
        tb.handlerTable_["TENew"](tb);
        if (PPCTERec* te = tb.findTE(tb.cpu_.gpr[3])) {
            te->styled = true;
            te->charStyles.clear();
            te->nullStyle.font  = te->txFont;
            te->nullStyle.face  = te->txFace;
            te->nullStyle.size  = te->txSize;
            te->nullStyle.color = tb.qd_.state().foreColor;
            te->hasNullStyle = false;
            int h = 0, a = 0;
            tb.teLineMetrics(*te, 0, h, a);
            te->lineHeight = static_cast<int16_t>(h);
            te->fontAscent = static_cast<int16_t>(a);
            tb.teSyncToRam(*te);
        }
    });
    reg("TEDispose",  [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        for (auto it = tb.teRecs_.begin(); it != tb.teRecs_.end(); ++it) {
            if (it->handle == h) {
                if (it->hText) tb.mem_.disposeHandle(it->hText);
                tb.teRecs_.erase(it);
                break;
            }
        }
        tb.mem_.disposeHandle(h);
    });
    reg("TESetText",  [](PPCToolbox& tb) {
        uint32_t ptr = tb.argU32(0), len = tb.argU32(1), teH = tb.argU32(2);
        if (PPCTERec* te = tb.findTE(teH)) {
            te->text.resize(len);
            if (ptr && len > 0u) tb.mem_.readBytes(ptr, &te->text[0], len);
            if (te->styled) {
                PPCTERec::Style st = te->charStyles.empty() ? te->nullStyle : te->charStyles.front();
                te->charStyles.assign(len, st);
                te->hasNullStyle = false;
            }
            te->selStart = te->selEnd = static_cast<int32_t>(len);
            tb.teCalText(*te);
            return;
        }
        uint32_t hText = tb.mem_.newHandle(len, true);
        if (hText && len > 0u) tb.mem_.blockMove(ptr, tb.mem_.derefHandle(hText), len);
        uint32_t p = tb.mem_.derefHandle(teH);
        if (p) { tb.mem_.write32(p + 62u, hText); tb.mem_.write16(p + 60u, static_cast<uint16_t>(len)); }
    });
    reg("TEGetText",  [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0);
        if (PPCTERec* te = tb.findTE(h)) { tb.retU32(te->hText); return; }
        uint32_t p = tb.mem_.derefHandle(h);
        tb.retU32(p ? tb.mem_.read32(p + 62u) : 0u);
    });
    reg("TEActivate",    [](PPCToolbox& tb) {
        if (PPCTERec* te = tb.findTE(tb.argU32(0))) {
            te->active = true; te->caretVisible = true; te->lastBlinkTick = tb.ticks_;
            tb.teSyncToRam(*te); tb.teDraw(*te);
        }
    });
    reg("TEDeactivate",  [](PPCToolbox& tb) {
        if (PPCTERec* te = tb.findTE(tb.argU32(0))) {
            te->active = false; te->caretVisible = false;
            tb.teSyncToRam(*te); tb.teDraw(*te);
        }
    });
    reg("TEIdle",        [](PPCToolbox& tb) {
        if (PPCTERec* te = tb.findTE(tb.argU32(0))) {
            if (te->active && te->selStart == te->selEnd && (tb.ticks_ - te->lastBlinkTick) >= 30u) {
                te->caretVisible = !te->caretVisible;
                te->lastBlinkTick = tb.ticks_;
                tb.teDraw(*te);
            }
        }
    });
    reg("TEUpdate",      [](PPCToolbox& tb) {
        uint32_t rPtr = tb.argU32(0);
        if (PPCTERec* te = tb.findTE(tb.argU32(1))) {
            MacRect r = rPtr ? tb.mem_.readRect(rPtr) : te->viewRect;
            tb.teDraw(*te, &r);
        }
    });
    reg("TECalText",     [](PPCToolbox& tb) {
        if (PPCTERec* te = tb.findTE(tb.argU32(0))) tb.teCalText(*te);
    });
    reg("TEScroll",      [](PPCToolbox& tb) {
        int16_t dh = tb.argI16(0), dv = tb.argI16(1);
        if (PPCTERec* te = tb.findTE(tb.argU32(2))) {
            te->destRect.left   = static_cast<int16_t>(te->destRect.left   + dh);
            te->destRect.right  = static_cast<int16_t>(te->destRect.right  + dh);
            te->destRect.top    = static_cast<int16_t>(te->destRect.top    + dv);
            te->destRect.bottom = static_cast<int16_t>(te->destRect.bottom + dv);
            tb.teSyncToRam(*te);
            tb.teDraw(*te);
        }
    });
    reg("TEAutoView",    [](PPCToolbox& tb) {
        if (PPCTERec* te = tb.findTE(tb.argU32(1))) te->autoView = tb.argBool(0);
    });
    reg("TEPinScroll",   [](PPCToolbox& tb) {
        int16_t dh = tb.argI16(0), dv = tb.argI16(1);
        if (PPCTERec* te = tb.findTE(tb.argU32(2))) {
            int16_t curOffY = static_cast<int16_t>(te->destRect.top - te->viewRect.top);
            int32_t totalH  = static_cast<int32_t>(te->lineStarts.size()) * std::max<int16_t>(1, te->lineHeight);
            int32_t minOffY = std::min<int32_t>(0, te->viewRect.height() - totalH);
            int16_t newOffY = static_cast<int16_t>(std::clamp<int32_t>(curOffY + dv, minOffY, 0));
            int16_t actDv   = static_cast<int16_t>(newOffY - curOffY);
            int16_t curOffX = static_cast<int16_t>(te->destRect.left - te->viewRect.left);
            int16_t newOffX = static_cast<int16_t>(std::min<int32_t>(0, curOffX + dh));
            int16_t actDh   = static_cast<int16_t>(newOffX - curOffX);
            te->destRect.left   = static_cast<int16_t>(te->destRect.left   + actDh);
            te->destRect.right  = static_cast<int16_t>(te->destRect.right  + actDh);
            te->destRect.top    = static_cast<int16_t>(te->destRect.top    + actDv);
            te->destRect.bottom = static_cast<int16_t>(te->destRect.bottom + actDv);
            tb.teSyncToRam(*te);
            tb.teDraw(*te);
        }
    });
    reg("TESelView",     [](PPCToolbox& tb) {
        if (PPCTERec* te = tb.findTE(tb.argU32(0))) {
            if (!te->autoView) return;
            size_t li = 0;
            for (size_t i = 1; i < te->lineStarts.size(); ++i) {
                if (te->lineStarts[i] <= te->selStart) li = i;
                else break;
            }
            int lineY = tb.teLineTop(*te, li);
            int lh = te->lineHeight;
            int16_t dv = 0;
            if (lineY < te->viewRect.top) {
                dv = static_cast<int16_t>(te->viewRect.top - lineY);
            } else if (lineY + lh > te->viewRect.bottom) {
                dv = static_cast<int16_t>(te->viewRect.bottom - (lineY + lh));
            }
            if (dv != 0) {
                int16_t curOffY = static_cast<int16_t>(te->destRect.top - te->viewRect.top);
                int32_t totalH  = static_cast<int32_t>(te->lineStarts.size()) * std::max<int16_t>(1, te->lineHeight);
                int32_t minOffY = std::min<int32_t>(0, te->viewRect.height() - totalH);
                int16_t newOffY = static_cast<int16_t>(std::clamp<int32_t>(curOffY + dv, minOffY, 0));
                int16_t actDv   = static_cast<int16_t>(newOffY - curOffY);
                te->destRect.top    = static_cast<int16_t>(te->destRect.top    + actDv);
                te->destRect.bottom = static_cast<int16_t>(te->destRect.bottom + actDv);
                tb.teSyncToRam(*te);
                tb.teDraw(*te);
            }
        }
    });
    reg("TEFeatureFlag", [](PPCToolbox& tb) {
        int16_t feature = tb.argI16(0);
        int16_t action  = tb.argI16(1);
        PPCTERec* te = tb.findTE(tb.argU32(2));
        if (!te || feature < 0 || feature >= 16) { tb.retI16(0); return; }
        uint16_t bit = static_cast<uint16_t>(1u << feature);
        int16_t prev = (te->featureFlags & bit) ? 1 : 0;
        if (action == 1) { // teBitSet
            te->featureFlags |= bit;
            if (feature == 0) te->autoView = true; // teFAutoScroll
        } else if (action == 0) { // teBitClear
            te->featureFlags &= static_cast<uint16_t>(~bit);
            if (feature == 0) te->autoView = false;
        }
        tb.retI16(prev);
    });
    reg("TESetSelect",   [](PPCToolbox& tb) {
        int32_t s0 = tb.argI32(0), s1 = tb.argI32(1);
        if (PPCTERec* te = tb.findTE(tb.argU32(2))) {
            int32_t n = static_cast<int32_t>(te->text.size());
            s0 = std::clamp(s0, 0, n);
            s1 = std::clamp(s1, 0, n);
            if (s0 > s1) std::swap(s0, s1);
            te->selStart = s0; te->selEnd = s1; te->anchor = s0;
            te->hasNullStyle = false;
            tb.teSyncToRam(*te);
            tb.teDraw(*te);
        }
    });
    reg("TESetJust",     [](PPCToolbox& tb) {
        if (PPCTERec* te = tb.findTE(tb.argU32(1))) { te->just = tb.argI16(0); tb.teSyncToRam(*te); tb.teDraw(*te); }
    });
    reg("TESetAlignment", handlerTable_["TESetJust"]);
    reg("TEClick", [](PPCToolbox& tb) {
        MacPoint pt = unpackPoint(tb.argU32(0));
        bool extend = tb.argBool(1);
        PPCTERec* te = tb.findTE(tb.argU32(2));
        if (!te) return;
        int32_t off = tb.tePointToOffset(*te, pt);
        if (extend) {
            if (off < te->anchor) { te->selStart = off; te->selEnd = te->anchor; }
            else                  { te->selStart = te->anchor; te->selEnd = off; }
        } else if (tb.lastClickWasDouble_ && !te->text.empty()) {
            int32_t n = static_cast<int32_t>(te->text.size());
            int32_t pos = std::clamp(off, 0, std::max(0, n - 1));
            auto isWord = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
            int32_t w0 = pos, w1 = pos;
            if (isWord(te->text[static_cast<size_t>(pos)])) {
                while (w0 > 0 && isWord(te->text[static_cast<size_t>(w0 - 1)])) --w0;
                while (w1 < n && isWord(te->text[static_cast<size_t>(w1)])) ++w1;
            } else {
                w1 = std::min(n, pos + 1);
            }
            te->selStart = w0; te->selEnd = w1; te->anchor = w0;
        } else {
            te->selStart = te->selEnd = te->anchor = off;
        }
        tb.teSyncToRam(*te);
        tb.teDraw(*te);
    });
    reg("TEKey", [](PPCToolbox& tb) {
        uint8_t ch = static_cast<uint8_t>(tb.argU32(0) & 0xFFu);
        PPCTERec* te = tb.findTE(tb.argU32(1));
        if (!te) return;
        int32_t n = static_cast<int32_t>(te->text.size());
        if (ch == 28u) { // Left arrow
            int32_t p = (te->selStart != te->selEnd) ? te->selStart : std::max(0, te->selStart - 1);
            te->selStart = te->selEnd = te->anchor = p;
        } else if (ch == 29u) { // Right arrow
            int32_t p = (te->selStart != te->selEnd) ? te->selEnd : std::min(n, te->selEnd + 1);
            te->selStart = te->selEnd = te->anchor = p;
        } else if (ch == 8u) { // Backspace
            if (te->selStart != te->selEnd) {
                tb.teReplaceSelection(*te, "");
            } else if (te->selStart > 0) {
                te->selStart--;
                tb.teReplaceSelection(*te, "");
            }
        } else if (ch == 13u || ch == '\n' || ch == '\t' || (ch >= 32u && ch < 127u)) {
            char c = (ch == '\n') ? '\r' : static_cast<char>(ch);
            tb.teReplaceSelection(*te, std::string(1, c));
        }
        tb.teSyncToRam(*te);
        tb.teDraw(*te);
    });
    reg("TEInsert",      [](PPCToolbox& tb) {
        uint32_t ptr = tb.argU32(0), len = tb.argU32(1);
        if (PPCTERec* te = tb.findTE(tb.argU32(2))) {
            std::string ins(len, '\0');
            if (ptr && len > 0u) tb.mem_.readBytes(ptr, &ins[0], len);
            tb.teReplaceSelection(*te, ins);
            tb.teDraw(*te);
        }
    });
    // TEStyleInsert(text, length, StScrpHandle, hTE): StScrpRec = {short scrpNStyles; ScrpSTElement[20 bytes]}
    reg("TEStyleInsert", [](PPCToolbox& tb) {
        uint32_t ptr = tb.argU32(0), len = tb.argU32(1), hSt = tb.argU32(2);
        PPCTERec* te = tb.findTE(tb.argU32(3));
        if (!te) return;
        std::string ins(len, '\0');
        if (ptr && len > 0u) tb.mem_.readBytes(ptr, &ins[0], len);
        int32_t at = std::clamp<int32_t>(te->selStart, 0, static_cast<int32_t>(te->text.size()));
        tb.teReplaceSelection(*te, ins);
        uint32_t sp = hSt ? tb.mem_.derefHandle(hSt) : 0u;
        if (te->styled && sp && len > 0u) {
            int n = std::min<int>(static_cast<int16_t>(tb.mem_.read16(sp)), 4096);
            for (int i = 0; i < n; ++i) {
                uint32_t e = sp + 2u + static_cast<uint32_t>(i) * 20u;
                int32_t start = static_cast<int32_t>(tb.mem_.read32(e));
                int32_t end = (i + 1 < n) ? static_cast<int32_t>(tb.mem_.read32(e + 20u)) : static_cast<int32_t>(len);
                PPCTERec::Style st;
                st.font  = static_cast<int16_t>(tb.mem_.read16(e + 8u));
                st.face  = tb.mem_.read8(e + 10u);
                st.size  = static_cast<int16_t>(tb.mem_.read16(e + 12u));
                st.color = {static_cast<uint8_t>(tb.mem_.read16(e + 14u) >> 8),
                            static_cast<uint8_t>(tb.mem_.read16(e + 16u) >> 8),
                            static_cast<uint8_t>(tb.mem_.read16(e + 18u) >> 8)};
                if (st.size <= 0) st.size = 12;
                start = std::clamp<int32_t>(start, 0, static_cast<int32_t>(len));
                end   = std::clamp<int32_t>(end, start, static_cast<int32_t>(len));
                for (int32_t k = start; k < end; ++k) {
                    size_t idx = static_cast<size_t>(at + k);
                    if (idx < te->charStyles.size()) te->charStyles[idx] = st;
                }
            }
            tb.teCalText(*te);
        }
        tb.teDraw(*te);
    });
    reg("TEDelete",      [](PPCToolbox& tb) {
        if (PPCTERec* te = tb.findTE(tb.argU32(0))) {
            tb.teReplaceSelection(*te, "");
            tb.teDraw(*te);
        }
    });
    reg("TECopy",        [](PPCToolbox& tb) {
        if (PPCTERec* te = tb.findTE(tb.argU32(0))) {
            if (te->selEnd > te->selStart) {
                tb.scrapText_ = te->text.substr(static_cast<size_t>(te->selStart),
                                                static_cast<size_t>(te->selEnd - te->selStart));
                ++tb.scrapCount_;
                if (tb.onSetClipboard) tb.onSetClipboard(tb.scrapText_);
            }
        }
    });
    reg("TECut",         [](PPCToolbox& tb) {
        if (PPCTERec* te = tb.findTE(tb.argU32(0))) {
            if (te->selEnd > te->selStart) {
                tb.scrapText_ = te->text.substr(static_cast<size_t>(te->selStart),
                                                static_cast<size_t>(te->selEnd - te->selStart));
                ++tb.scrapCount_;
                if (tb.onSetClipboard) tb.onSetClipboard(tb.scrapText_);
                tb.teReplaceSelection(*te, "");
                tb.teDraw(*te);
            }
        }
    });
    reg("TEPaste",       [](PPCToolbox& tb) {
        if (PPCTERec* te = tb.findTE(tb.argU32(0))) {
            std::string clip = tb.scrapText_;
            if (tb.onGetClipboard) {
                std::string host = tb.onGetClipboard();
                if (!host.empty()) clip = host;
            }
            if (!clip.empty()) {
                tb.teReplaceSelection(*te, clip);
                tb.teDraw(*te);
            }
        }
    });
    reg("TEGetHeight",   [](PPCToolbox& tb) {
        int32_t endL = tb.argI32(0), startL = tb.argI32(1);
        if (PPCTERec* te = tb.findTE(tb.argU32(2))) {
            if (!te->styled) {
                int32_t n = std::max<int32_t>(1, std::abs(endL - startL) + 1);
                tb.retI32(n * te->lineHeight);
                return;
            }
            // Styled: sum of per-line heights, lines numbered from 1 (inclusive range)
            if (startL > endL) std::swap(startL, endL);
            int32_t nl = static_cast<int32_t>(te->lineStarts.size());
            int32_t a0 = std::clamp<int32_t>(startL, 1, std::max<int32_t>(1, nl));
            int32_t a1 = std::clamp<int32_t>(endL, a0, std::max<int32_t>(1, nl));
            int32_t total = 0;
            for (int32_t li = a0; li <= a1; ++li) {
                int h = 0, a = 0;
                tb.teLineMetrics(*te, static_cast<size_t>(li - 1), h, a);
                total += h;
            }
            tb.retI32(total);
            return;
        }
        tb.retI32(14);
    });
    // TESetStyle(mode, const TextStyle*, fRedraw, hTE): TextStyle = {tsFont@0, tsFace@2, tsSize@4, tsColor@6}
    reg("TESetStyle",    [](PPCToolbox& tb) {
        int16_t mode = tb.argI16(0);
        uint32_t tsp = tb.argU32(1);
        bool redraw  = tb.argBool(2);
        PPCTERec* te = tb.findTE(tb.argU32(3));
        if (!te || !tsp) return;
        PPCTERec::Style ns;
        ns.font  = static_cast<int16_t>(tb.mem_.read16(tsp));
        ns.face  = tb.mem_.read8(tsp + 2u);
        ns.size  = static_cast<int16_t>(tb.mem_.read16(tsp + 4u));
        ns.color = {static_cast<uint8_t>(tb.mem_.read16(tsp + 6u) >> 8),
                    static_cast<uint8_t>(tb.mem_.read16(tsp + 8u) >> 8),
                    static_cast<uint8_t>(tb.mem_.read16(tsp + 10u) >> 8)};
        const bool doFont = (mode & 1) != 0, doFace = (mode & 2) != 0, doSize = (mode & 4) != 0;
        const bool doColor = (mode & 8) != 0, addSize = (mode & 16) != 0, doToggle = (mode & 32) != 0;
        int32_t n  = static_cast<int32_t>(te->text.size());
        int32_t s0 = std::clamp<int32_t>(te->selStart, 0, n), s1 = std::clamp<int32_t>(te->selEnd, s0, n);
        if (!te->styled) {
            // Monostyled records apply the change to the whole text
            if (doFont) te->txFont = ns.font;
            if (doFace) te->txFace = ns.face ? static_cast<uint8_t>(te->txFace | ns.face) : 0u;
            if (doSize) te->txSize = ns.size;
            if (addSize) te->txSize = static_cast<int16_t>(std::max(1, te->txSize + ns.size));
            tb.teCalText(*te);
            if (redraw) tb.teDraw(*te);
            return;
        }
        if (te->charStyles.size() != te->text.size()) te->charStyles.resize(te->text.size(), te->nullStyle);
        // doToggle + doFace: remove the face bits when continuous over the range, else add them
        bool faceAllSet = true;
        if (doToggle && doFace) {
            if (s1 > s0) {
                for (int32_t i = s0; i < s1; ++i)
                    if ((te->charStyles[static_cast<size_t>(i)].face & ns.face) != ns.face) { faceAllSet = false; break; }
            } else {
                faceAllSet = (tb.teStyleAt(*te, s0 > 0 ? s0 - 1 : 0).face & ns.face) == ns.face;
                if (te->hasNullStyle) faceAllSet = (te->nullStyle.face & ns.face) == ns.face;
            }
        }
        auto apply = [&](PPCTERec::Style& st) {
            if (doFont) st.font = ns.font;
            if (doFace) {
                if (doToggle)      st.face = faceAllSet ? static_cast<uint8_t>(st.face & ~ns.face) : static_cast<uint8_t>(st.face | ns.face);
                else if (ns.face)  st.face = static_cast<uint8_t>(st.face | ns.face);
                else               st.face = 0u;
            }
            if (doSize)  st.size = ns.size > 0 ? ns.size : st.size;
            if (addSize) st.size = static_cast<int16_t>(std::clamp(st.size + ns.size, 1, 127));
            if (doColor) st.color = ns.color;
        };
        if (s1 > s0) {
            for (int32_t i = s0; i < s1; ++i) apply(te->charStyles[static_cast<size_t>(i)]);
        } else {
            if (!te->hasNullStyle) te->nullStyle = tb.teStyleAt(*te, s0 > 0 ? s0 - 1 : 0);
            apply(te->nullStyle);
            te->hasNullStyle = true;
        }
        tb.teCalText(*te);
        if (redraw) tb.teDraw(*te);
    });
    // TEGetStyle(offset, TextStyle*, short* lineHeight, short* fontAscent, hTE)
    reg("TEGetStyle",    [](PPCToolbox& tb) {
        int32_t off = tb.argI32(0);
        uint32_t tsp = tb.argU32(1), lhp = tb.argU32(2), fap = tb.argU32(3);
        PPCTERec* te = tb.findTE(tb.argU32(4));
        if (!te) return;
        int32_t n = static_cast<int32_t>(te->text.size());
        off = std::clamp<int32_t>(off, 0, n);
        PPCTERec::Style st = (te->hasNullStyle && te->selStart == te->selEnd && off == te->selStart)
                                 ? te->nullStyle : tb.teStyleAt(*te, off < n ? off : n - 1);
        if (tsp) {
            tb.mem_.write16(tsp, static_cast<uint16_t>(st.font));
            tb.mem_.write8(tsp + 2u, st.face);
            tb.mem_.write8(tsp + 3u, 0u);
            tb.mem_.write16(tsp + 4u, static_cast<uint16_t>(st.size));
            tb.mem_.write16(tsp + 6u,  static_cast<uint16_t>(st.color.r * 257u));
            tb.mem_.write16(tsp + 8u,  static_cast<uint16_t>(st.color.g * 257u));
            tb.mem_.write16(tsp + 10u, static_cast<uint16_t>(st.color.b * 257u));
        }
        size_t li = 0;
        while (li + 1u < te->lineStarts.size() && te->lineStarts[li + 1u] <= off) ++li;
        int h = 0, a = 0;
        tb.teLineMetrics(*te, li, h, a);
        if (lhp) tb.mem_.write16(lhp, static_cast<uint16_t>(h));
        if (fap) tb.mem_.write16(fap, static_cast<uint16_t>(a));
    });
    // TEContinuousStyle(short* mode, TextStyle* aStyle, hTE) -> Boolean
    reg("TEContinuousStyle", [](PPCToolbox& tb) {
        uint32_t mp = tb.argU32(0), tsp = tb.argU32(1);
        PPCTERec* te = tb.findTE(tb.argU32(2));
        if (!te || !mp) { tb.retBool(false); return; }
        int16_t mode = static_cast<int16_t>(tb.mem_.read16(mp));
        int32_t n  = static_cast<int32_t>(te->text.size());
        int32_t s0 = std::clamp<int32_t>(te->selStart, 0, n), s1 = std::clamp<int32_t>(te->selEnd, s0, n);
        PPCTERec::Style first;
        bool contFont = true, contSize = true, contColor = true;
        uint8_t faceAnd = 0xFFu;
        if (s1 > s0 && te->styled) {
            first = tb.teStyleAt(*te, s0);
            for (int32_t i = s0; i < s1; ++i) {
                PPCTERec::Style st = tb.teStyleAt(*te, i);
                contFont  = contFont  && st.font == first.font;
                contSize  = contSize  && st.size == first.size;
                contColor = contColor && st.color.r == first.color.r && st.color.g == first.color.g &&
                                         st.color.b == first.color.b;
                faceAnd = static_cast<uint8_t>(faceAnd & st.face);
            }
        } else {
            first = te->hasNullStyle ? te->nullStyle : tb.teStyleAt(*te, s0 > 0 ? s0 - 1 : 0);
            faceAnd = first.face;
        }
        int16_t outMode = mode;
        if ((mode & 1) && !contFont)  outMode = static_cast<int16_t>(outMode & ~1);
        if ((mode & 4) && !contSize)  outMode = static_cast<int16_t>(outMode & ~4);
        if ((mode & 8) && !contColor) outMode = static_cast<int16_t>(outMode & ~8);
        if (tsp) {
            if (outMode & 1) tb.mem_.write16(tsp, static_cast<uint16_t>(first.font));
            if (mode & 2)    { tb.mem_.write8(tsp + 2u, faceAnd); tb.mem_.write8(tsp + 3u, 0u); }
            if (outMode & 4) tb.mem_.write16(tsp + 4u, static_cast<uint16_t>(first.size));
            if (outMode & 8) {
                tb.mem_.write16(tsp + 6u,  static_cast<uint16_t>(first.color.r * 257u));
                tb.mem_.write16(tsp + 8u,  static_cast<uint16_t>(first.color.g * 257u));
                tb.mem_.write16(tsp + 10u, static_cast<uint16_t>(first.color.b * 257u));
            }
        }
        tb.mem_.write16(mp, static_cast<uint16_t>(outMode));
        tb.retBool(outMode == mode);
    });
    // TEGetPoint(offset, hTE) -> Point (bottom-left of the character, v << 16 | h)
    reg("TEGetPoint",    [](PPCToolbox& tb) {
        int32_t off = tb.argI32(0);
        PPCTERec* te = tb.findTE(tb.argU32(1));
        if (!te || te->lineStarts.empty()) { tb.retU32(0u); return; }
        int32_t n = static_cast<int32_t>(te->text.size());
        off = std::clamp<int32_t>(off, 0, n);
        size_t li = 0;
        while (li + 1u < te->lineStarts.size() && te->lineStarts[li + 1u] <= off) ++li;
        int32_t s0 = te->lineStarts[li];
        int32_t s1 = (li + 1u < te->lineStarts.size()) ? te->lineStarts[li + 1u] : n;
        int32_t visEnd = s1;
        if (visEnd > s0 && (te->text[static_cast<size_t>(visEnd - 1)] == '\r' ||
                            te->text[static_cast<size_t>(visEnd - 1)] == '\n')) --visEnd;
        int lineW = 0, xOff = 0;
        for (int32_t i = s0; i < visEnd; ++i) {
            int w = tb.teCharWidth(*te, i);
            if (i < off) xOff += w;
            lineW += w;
        }
        int x0 = te->destRect.left + 2;
        if (te->just == 1) x0 = te->destRect.left + std::max(0, (te->destRect.width() - lineW) / 2);
        else if (te->just == -1) x0 = te->destRect.right - 2 - lineW;
        int h = 0, a = 0;
        tb.teLineMetrics(*te, li, h, a);
        int v = tb.teLineTop(*te, li) + h;
        tb.retU32((static_cast<uint32_t>(static_cast<uint16_t>(v)) << 16) |
                   static_cast<uint16_t>(x0 + xOff));
    });
    // TEGetOffset(Point, hTE) -> short
    reg("TEGetOffset",   [](PPCToolbox& tb) {
        uint32_t pp = tb.argU32(0);
        MacPoint pt{static_cast<int16_t>(pp >> 16), static_cast<int16_t>(pp & 0xFFFFu)};
        PPCTERec* te = tb.findTE(tb.argU32(1));
        tb.retI16(te ? static_cast<int16_t>(tb.tePointToOffset(*te, pt)) : 0);
    });
    reg("TETextBox",     [](PPCToolbox& tb) {
        uint32_t buf = tb.argU32(0); int32_t len = tb.argI32(1);
        MacRect box = tb.mem_.readRect(tb.argU32(2));
        int16_t just = tb.argI16(3);
        PPCTERec tmp;
        tmp.destRect = box; tmp.viewRect = box; tmp.just = just;
        tmp.inPort = tb.currentPort_;
        tmp.txFont = tb.qd_.state().txFont; tmp.txFace = tb.qd_.state().txFace;
        tmp.txSize = tb.qd_.state().txSize > 0 ? tb.qd_.state().txSize : 12;
        tmp.fontAscent = static_cast<int16_t>(BitmapFonts::fontAscent(tmp.txFont));
        tmp.lineHeight = static_cast<int16_t>(std::max(12, BitmapFonts::lineHeight(tmp.txFont) + 2));
        if (buf && len > 0) {
            tmp.text.resize(static_cast<size_t>(std::min<int32_t>(len, 4096)));
            tb.mem_.readBytes(buf, &tmp.text[0], static_cast<uint32_t>(tmp.text.size()));
        }
        tb.teCalText(tmp);
        tb.teDraw(tmp, &box);
    });

    // ---- File Manager (backed by MacVFS!) ----
    reg("FindFolder", [](PPCToolbox& tb) {
        int16_t outV = 0; int32_t outD = 0;
        int16_t err = tb.vfs_.findFolder(tb.argI16(0), tb.argU32(1), tb.argBool(2), outV, outD);
        if (err == 0) {
            if (tb.argU32(3)) tb.mem_.write16(tb.argU32(3), static_cast<uint16_t>(outV));
            if (tb.argU32(4)) tb.mem_.write32(tb.argU32(4), static_cast<uint32_t>(outD));
        }
        tb.retI16(err);
    });
    reg("FSMakeFSSpec", [](PPCToolbox& tb) {
        int16_t vRef = tb.argI16(0);
        int32_t dirID = tb.argI32(1);
        std::string name = tb.mem_.readPString(tb.argU32(2));
        uint32_t spec = tb.argU32(3);
        int32_t parentId = dirID; std::string leaf;
        int16_t err = tb.vfs_.resolveParentAndName(vRef, dirID, name, parentId, leaf);
        if (spec) {
            tb.mem_.write16(spec + 0u, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
            tb.mem_.write32(spec + 2u, static_cast<uint32_t>(parentId));
            tb.mem_.writePString(spec + 6u, leaf, 63);
        }
        if (err == 0 && !tb.vfs_.resolveNode(MacVFS::DEFAULT_VREFNUM, parentId, leaf)) err = MacVFS::fnfErr;
        tb.retI16(err);
    });
    reg("FSpCreate", [](PPCToolbox& tb) {
        uint32_t spec = tb.argU32(0);
        tb.retI16(tb.vfs_.createFile(static_cast<int16_t>(tb.mem_.read16(spec)),
                  static_cast<int32_t>(tb.mem_.read32(spec + 2u)),
                  tb.mem_.readPString(spec + 6u), tb.argU32(2), tb.argU32(1)));
    });
    reg("FSpOpenDF", [](PPCToolbox& tb) {
        uint32_t spec = tb.argU32(0); int16_t ref = 0;
        int16_t err = tb.vfs_.openFork(static_cast<int16_t>(tb.mem_.read16(spec)),
                      static_cast<int32_t>(tb.mem_.read32(spec + 2u)),
                      tb.mem_.readPString(spec + 6u), false, static_cast<uint8_t>(tb.argU32(1)), ref);
        if (tb.argU32(2)) tb.mem_.write16(tb.argU32(2), static_cast<uint16_t>(ref));
        tb.retI16(err);
    });
    reg("FSpOpenRF", [](PPCToolbox& tb) {
        uint32_t spec = tb.argU32(0); int16_t ref = 0;
        int16_t err = tb.vfs_.openFork(static_cast<int16_t>(tb.mem_.read16(spec)),
                      static_cast<int32_t>(tb.mem_.read32(spec + 2u)),
                      tb.mem_.readPString(spec + 6u), true, static_cast<uint8_t>(tb.argU32(1)), ref);
        if (tb.argU32(2)) tb.mem_.write16(tb.argU32(2), static_cast<uint16_t>(ref));
        tb.retI16(err);
    });
    reg("FSpDelete", [](PPCToolbox& tb) {
        uint32_t spec = tb.argU32(0);
        tb.retI16(tb.vfs_.deleteItem(static_cast<int16_t>(tb.mem_.read16(spec)),
                  static_cast<int32_t>(tb.mem_.read32(spec + 2u)), tb.mem_.readPString(spec + 6u)));
    });
    reg("FSpCatMove", [](PPCToolbox& tb) {
        uint32_t src = tb.argU32(0), dst = tb.argU32(1);
        if (!src || !dst) { tb.retI16(MacVFS::paramErr); return; }
        tb.retI16(tb.vfs_.catMove(static_cast<int16_t>(tb.mem_.read16(src)),
                                  static_cast<int32_t>(tb.mem_.read32(src + 2u)), tb.mem_.readPString(src + 6u),
                                  static_cast<int32_t>(tb.mem_.read32(dst + 2u)), tb.mem_.readPString(dst + 6u)));
    });
    reg("FSpExchangeFiles", [](PPCToolbox& tb) {
        uint32_t s1 = tb.argU32(0), s2 = tb.argU32(1);
        if (!s1 || !s2) { tb.retI16(MacVFS::paramErr); return; }
        tb.retI16(tb.vfs_.exchangeFiles(static_cast<int16_t>(tb.mem_.read16(s1)),
                                        static_cast<int32_t>(tb.mem_.read32(s1 + 2u)), tb.mem_.readPString(s1 + 6u),
                                        static_cast<int16_t>(tb.mem_.read16(s2)),
                                        static_cast<int32_t>(tb.mem_.read32(s2 + 2u)), tb.mem_.readPString(s2 + 6u)));
    });
    reg("FSClose", [](PPCToolbox& tb) { tb.retI16(tb.vfs_.closeFork(tb.argI16(0))); });
    reg("FSRead", [](PPCToolbox& tb) {
        int16_t ref = tb.argI16(0); uint32_t cntPtr = tb.argU32(1), bufPtr = tb.argU32(2);
        uint32_t req = cntPtr ? tb.mem_.read32(cntPtr) : 0u;
        std::vector<uint8_t> tmp(req);
        uint32_t act = 0, newPos = 0;
        int16_t err = tb.vfs_.readFork(ref, tmp.data(), req, 0, 0, act, newPos);
        if (act > 0u && bufPtr) tb.mem_.writeBytes(bufPtr, tmp.data(), act);
        if (cntPtr) tb.mem_.write32(cntPtr, act);
        tb.retI16(err);
    });
    reg("FSWrite", [](PPCToolbox& tb) {
        int16_t ref = tb.argI16(0); uint32_t cntPtr = tb.argU32(1), bufPtr = tb.argU32(2);
        uint32_t req = cntPtr ? tb.mem_.read32(cntPtr) : 0u;
        std::vector<uint8_t> tmp(req);
        if (req > 0u && bufPtr) tb.mem_.readBytes(bufPtr, tmp.data(), req);
        uint32_t act = 0, newPos = 0;
        int16_t err = tb.vfs_.writeFork(ref, tmp.data(), req, 0, 0, act, newPos);
        if (cntPtr) tb.mem_.write32(cntPtr, act);
        tb.retI16(err);
    });
    reg("GetEOF", [](PPCToolbox& tb) {
        uint32_t eof = 0;
        int16_t err = tb.vfs_.getEOF(tb.argI16(0), eof);
        if (tb.argU32(1)) tb.mem_.write32(tb.argU32(1), eof);
        tb.retI16(err);
    });
    reg("SetEOF", [](PPCToolbox& tb) { tb.retI16(tb.vfs_.setEOF(tb.argI16(0), tb.argU32(1))); });
    reg("GetFPos", [](PPCToolbox& tb) {
        uint32_t pos = 0;
        int16_t err = tb.vfs_.getFPos(tb.argI16(0), pos);
        if (tb.argU32(1)) tb.mem_.write32(tb.argU32(1), pos);
        tb.retI16(err);
    });
    reg("SetFPos", [](PPCToolbox& tb) {
        uint32_t newPos = 0;
        tb.retI16(tb.vfs_.setFPos(tb.argI16(0), tb.argU16(1), tb.argI32(2), newPos));
    });
    reg("FSOpen", [](PPCToolbox& tb) {
        int16_t ref = 0;
        int16_t err = tb.vfs_.openFork(tb.argI16(1), tb.vfs_.curDirID(), tb.mem_.readPString(tb.argU32(0)), false, 3, ref);
        if (tb.argU32(2)) tb.mem_.write16(tb.argU32(2), static_cast<uint16_t>(ref));
        tb.retI16(err);
    });
    reg("FSDelete", [](PPCToolbox& tb) {
        tb.retI16(tb.vfs_.deleteItem(tb.argI16(1), tb.vfs_.curDirID(), tb.mem_.readPString(tb.argU32(0))));
    });
    reg("Create", [](PPCToolbox& tb) {
        tb.retI16(tb.vfs_.createFile(tb.argI16(1), tb.vfs_.curDirID(), tb.mem_.readPString(tb.argU32(0)), tb.argU32(3), tb.argU32(2)));
    });
    reg("GetVol", [](PPCToolbox& tb) {
        if (tb.argU32(0)) tb.mem_.writePString(tb.argU32(0), tb.vfs_.volumeName());
        if (tb.argU32(1)) tb.mem_.write16(tb.argU32(1), static_cast<uint16_t>(tb.vfs_.curVolRefNum()));
        tb.retI16(0);
    });
    reg("FSpGetFInfo", [](PPCToolbox& tb) {
        uint32_t spec = tb.argU32(0), fndr = tb.argU32(1);
        auto* n = tb.vfs_.resolveNode(static_cast<int16_t>(tb.mem_.read16(spec)),
                                      static_cast<int32_t>(tb.mem_.read32(spec + 2u)),
                                      tb.mem_.readPString(spec + 6u));
        if (!n) { tb.retI16(MacVFS::fnfErr); return; }
        if (fndr) {
            tb.mem_.zeroBytes(fndr, 16u);
            tb.mem_.write32(fndr + 0u, n->fileType);
            tb.mem_.write32(fndr + 4u, n->creator);
            tb.mem_.write16(fndr + 8u, n->finderFlags);
        }
        tb.retI16(0);
    });
    reg("PBHGetVInfoSync", [](PPCToolbox& tb) {
        uint32_t pb = tb.argU32(0);
        if (pb) {
            tb.mem_.write16(pb + 16u, 0u); // ioResult = noErr
            uint32_t namePtr = tb.mem_.read32(pb + 18u);
            if (namePtr) tb.mem_.writePString(namePtr, tb.vfs_.volumeName());
            tb.mem_.write16(pb + 22u, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
            tb.mem_.write16(pb + 40u, 1024u);  // ioVNmAlBlks
            tb.mem_.write32(pb + 42u, 4096u);  // ioVAlBlkSiz
            tb.mem_.write16(pb + 54u, 512u);   // ioVFrBlk
        }
        tb.retI16(0);
    });
    reg("PBGetWDInfoSync", [](PPCToolbox& tb) {
        uint32_t pb = tb.argU32(0);
        if (pb) {
            int16_t wd = static_cast<int16_t>(tb.mem_.read16(pb + 22u));
            int16_t vRef = MacVFS::DEFAULT_VREFNUM; int32_t dirID = MacVFS::APP_DIR_ID; uint32_t procID = 0;
            tb.vfs_.resolveWD(wd, vRef, dirID, &procID);
            tb.mem_.write16(pb + 16u, 0u);
            tb.mem_.write16(pb + 32u, static_cast<uint16_t>(vRef));
            tb.mem_.write32(pb + 48u, static_cast<uint32_t>(dirID));
            tb.mem_.write32(pb + 28u, procID);
        }
        tb.retI16(0);
    });
    reg("PBAllocateSync", [](PPCToolbox& tb) {
        uint32_t pb = tb.argU32(0);
        int16_t err = 0;
        if (pb) {
            int16_t  refNum = static_cast<int16_t>(tb.mem_.read16(pb + 24u));
            uint32_t req    = tb.mem_.read32(pb + 36u);
            uint32_t curEof = 0u;
            if (refNum > 0 && tb.vfs_.getEOF(refNum, curEof) == 0) {
                uint32_t newEof = curEof + req;
                err = tb.vfs_.setEOF(refNum, newEof);
            }
            tb.mem_.write32(pb + 40u, err == 0 ? req : 0u); // ioActCount
            tb.mem_.write16(pb + 16u, static_cast<uint16_t>(err));
        }
        tb.retI16(err);
    });
    reg("PBAllocContigSync", handlerTable_["PBAllocateSync"]);
    // Standard File dialogs (return cancelled cleanly so headless apps never stall)
    reg("StandardGetFile", [](PPCToolbox& tb) { if (tb.argU32(3)) tb.mem_.write8(tb.argU32(3), 0u); });
    reg("SFGetFile",       [](PPCToolbox& tb) { if (tb.argU32(6)) tb.mem_.write8(tb.argU32(6), 0u); });
    reg("SFPutFile",       [](PPCToolbox& tb) { if (tb.argU32(4)) tb.mem_.write8(tb.argU32(4), 0u); });
    reg("SFPGetFile",      [](PPCToolbox& tb) { if (tb.argU32(6)) tb.mem_.write8(tb.argU32(6), 0u); });
    reg("SFPPutFile",      [](PPCToolbox& tb) {
        // SFPPutFile(where, prompt, origName, dlgHook, reply, dlgID, filterProc)
        uint32_t origNamePtr = tb.argU32(2);
        uint32_t replyPtr    = tb.argU32(4);
        if (replyPtr) {
            std::string fname = origNamePtr ? tb.mem_.readPString(origNamePtr) : "";
            if (fname.empty()) fname = "SpeedoTest";
            tb.mem_.write8(replyPtr + 0u, 1u); // good = true
            tb.mem_.write8(replyPtr + 1u, 0u); // copy = false
            tb.mem_.write32(replyPtr + 2u, fourCC("TEXT"));
            tb.mem_.write16(replyPtr + 6u, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
            tb.mem_.write16(replyPtr + 8u, 0u);
            tb.mem_.writePString(replyPtr + 10u, fname, 63);
        }
    });
    // AppleEvents extra helpers + HFS WDs / HOpen / HCreate / HDelete / HGetFInfo / PB* / MIDI / MACE
    reg("AECountItems",      [](PPCToolbox& tb) { if (tb.argU32(1)) tb.mem_.write32(tb.argU32(1), 0u); tb.retI16(0); });
    reg("AEGetNthPtr",       [](PPCToolbox& tb) { tb.retI16(-1701); });
    reg("AEGetParamDesc",    [](PPCToolbox& tb) { tb.retI16(-1701); });
    reg("AEGetAttributePtr", [](PPCToolbox& tb) { tb.retI16(-1701); });
    reg("AEDisposeDesc",     [](PPCToolbox& tb) { tb.retI16(0); });
    reg("HOpen", [](PPCToolbox& tb) {
        int16_t ref = 0;
        int16_t err = tb.vfs_.openFork(tb.argI16(0), tb.argI32(1), tb.mem_.readPString(tb.argU32(2)),
                                       false, static_cast<uint8_t>(tb.argU32(3)), ref);
        if (tb.argU32(4)) tb.mem_.write16(tb.argU32(4), static_cast<uint16_t>(ref));
        tb.retI16(err);
    });
    reg("HCreate", [](PPCToolbox& tb) {
        tb.retI16(tb.vfs_.createFile(tb.argI16(0), tb.argI32(1), tb.mem_.readPString(tb.argU32(2)),
                                     tb.argU32(4), tb.argU32(3)));
    });
    reg("HDelete", [](PPCToolbox& tb) {
        tb.retI16(tb.vfs_.deleteItem(tb.argI16(0), tb.argI32(1), tb.mem_.readPString(tb.argU32(2))));
    });
    reg("HGetFInfo", [](PPCToolbox& tb) {
        auto* n = tb.vfs_.resolveNode(tb.argI16(0), tb.argI32(1), tb.mem_.readPString(tb.argU32(2)));
        if (!n) { tb.retI16(MacVFS::fnfErr); return; }
        uint32_t fndr = tb.argU32(3);
        if (fndr) {
            tb.mem_.zeroBytes(fndr, 16u);
            tb.mem_.write32(fndr + 0u, n->fileType);
            tb.mem_.write32(fndr + 4u, n->creator);
            tb.mem_.write16(fndr + 8u, n->finderFlags);
        }
        tb.retI16(0);
    });
    reg("OpenWD", [](PPCToolbox& tb) {
        int16_t wd = 0;
        int16_t err = tb.vfs_.openWD(tb.argI16(0), tb.argI32(1), tb.argU32(2), wd);
        if (tb.argU32(3)) tb.mem_.write16(tb.argU32(3), static_cast<uint16_t>(wd));
        tb.retI16(err);
    });
    reg("CloseWD",   [](PPCToolbox& tb) { tb.retI16(tb.vfs_.closeWD(tb.argI16(0))); });
    reg("GetWDInfo", [](PPCToolbox& tb) {
        int16_t vRef = MacVFS::DEFAULT_VREFNUM; int32_t dirID = MacVFS::APP_DIR_ID; uint32_t procID = 0;
        bool ok = tb.vfs_.resolveWD(tb.argI16(0), vRef, dirID, &procID);
        if (tb.argU32(1)) tb.mem_.write16(tb.argU32(1), static_cast<uint16_t>(vRef));
        if (tb.argU32(2)) tb.mem_.write32(tb.argU32(2), static_cast<uint32_t>(dirID));
        if (tb.argU32(3)) tb.mem_.write32(tb.argU32(3), procID);
        tb.retI16(ok ? 0 : MacVFS::nsvErr);
    });
    reg("PBOpenWDSync", [](PPCToolbox& tb) {
        uint32_t pb = tb.argU32(0);
        if (!pb) { tb.retI16(-50); return; }
        int16_t vRef  = static_cast<int16_t>(tb.mem_.read16(pb + 22u));
        int32_t dirID = static_cast<int32_t>(tb.mem_.read32(pb + 48u));
        uint32_t namePtr = tb.mem_.read32(pb + 18u);
        std::string name = namePtr ? tb.mem_.readPString(namePtr) : "";
        if (!name.empty()) {
            const MacVFS::VfsNode* n = tb.vfs_.resolveNode(vRef, dirID, name);
            if (n && n->isDir) {
                dirID = n->id;
                vRef  = MacVFS::DEFAULT_VREFNUM;
            }
        }
        int16_t wd = 0;
        int16_t err = tb.vfs_.openWD(vRef, dirID, tb.mem_.read32(pb + 28u), wd);
        tb.mem_.write16(pb + 16u, static_cast<uint16_t>(err));
        if (err == 0) tb.mem_.write16(pb + 22u, static_cast<uint16_t>(wd));
        tb.retI16(err);
    });
    reg("PBCloseWDSync", [](PPCToolbox& tb) {
        uint32_t pb = tb.argU32(0);
        int16_t err = pb ? tb.vfs_.closeWD(static_cast<int16_t>(tb.mem_.read16(pb + 22u))) : -50;
        if (pb) tb.mem_.write16(pb + 16u, static_cast<uint16_t>(err));
        tb.retI16(err);
    });
    reg("PBDirCreateSync", [](PPCToolbox& tb) {
        uint32_t pb = tb.argU32(0);
        if (!pb) { tb.retI16(-50); return; }
        uint32_t namePtr = tb.mem_.read32(pb + 18u);
        int32_t newDirId = 0;
        int16_t err = tb.vfs_.createDir(static_cast<int16_t>(tb.mem_.read16(pb + 22u)),
                                        static_cast<int32_t>(tb.mem_.read32(pb + 48u)),
                                        namePtr ? tb.mem_.readPString(namePtr) : "", newDirId);
        tb.mem_.write16(pb + 16u, static_cast<uint16_t>(err));
        tb.mem_.write32(pb + 48u, static_cast<uint32_t>(newDirId));
        tb.retI16(err);
    });
    reg("PBGetCatInfoSync", [](PPCToolbox& tb) {
        uint32_t pb = tb.argU32(0);
        if (!pb) { tb.retI16(-50); return; }
        int16_t origVRef = static_cast<int16_t>(tb.mem_.read16(pb + 22u));
        M68kCPU bridgeCpu(tb.mem_);
        bridgeCpu.d[0] = 0x0009u; // _HFSDispatch GetCatInfo
        bridgeCpu.a[0] = pb;
        tb.vfs_.handleOSTrap(0xA260u, bridgeCpu, tb.mem_);
        // Preserve Working Directory refNum in ioVRefNum across indexed directory scans!
        if (origVRef < -1) tb.mem_.write16(pb + 22u, static_cast<uint16_t>(origVRef));
        tb.retI16(static_cast<int16_t>(bridgeCpu.d[0] & 0xFFFFu));
    });
    reg("MIDISignIn",     [](PPCToolbox& tb) { tb.retI16(-250); }); // midiNoClientErr -> game cleanly skips MIDI!
    reg("MIDISignOut",    [](PPCToolbox&) {});
    reg("MIDIAddPort",    [](PPCToolbox& tb) { tb.retI16(-250); });
    reg("MIDIRemovePort", [](PPCToolbox&) {});
    reg("Exp1to3", [](PPCToolbox& tb) {
        uint32_t src = tb.argU32(0), dst = tb.argU32(1), cnt = tb.argU32(2);
        uint32_t inStPtr = tb.argU32(3), outStPtr = tb.argU32(4);
        uint32_t numCh = std::max<uint32_t>(1u, tb.argU32(5)), whichCh = tb.argU32(6);
        if (!src || !dst || cnt == 0u || cnt > 1024u * 1024u) return;
        uint64_t inBytes = static_cast<uint64_t>(cnt) * 2u * numCh;
        uint64_t outBytes = static_cast<uint64_t>(cnt) * 6u;
        if (inBytes > 4u * 1024u * 1024u || outBytes > 4u * 1024u * 1024u) return;
        std::vector<uint8_t> inBuf(static_cast<size_t>(inBytes));
        std::vector<uint8_t> outBuf(static_cast<size_t>(outBytes), 0x80u);
        tb.mem_.readBytes(src, inBuf.data(), static_cast<uint32_t>(inBytes));
        uint8_t inSt[MacAudio::MACE_STATE_BLOCK_SIZE]{}, outSt[MacAudio::MACE_STATE_BLOCK_SIZE]{};
        if (inStPtr) tb.mem_.readBytes(inStPtr, inSt, sizeof(inSt));
        MacAudio::exp1to3(inBuf.data(), outBuf.data(), cnt,
                          inStPtr ? inSt : nullptr, outStPtr ? outSt : nullptr,
                          numCh, whichCh);
        tb.mem_.writeBytes(dst, outBuf.data(), static_cast<uint32_t>(outBytes));
        if (outStPtr) tb.mem_.writeBytes(outStPtr, outSt, sizeof(outSt));
    });
    reg("Exp1to6", [](PPCToolbox& tb) {
        uint32_t src = tb.argU32(0), dst = tb.argU32(1), cnt = tb.argU32(2);
        uint32_t inStPtr = tb.argU32(3), outStPtr = tb.argU32(4);
        uint32_t numCh = std::max<uint32_t>(1u, tb.argU32(5)), whichCh = tb.argU32(6);
        if (!src || !dst || cnt == 0u || cnt > 1024u * 1024u) return;
        uint64_t inBytes = static_cast<uint64_t>(cnt) * numCh;
        uint64_t outBytes = static_cast<uint64_t>(cnt) * 6u;
        if (inBytes > 4u * 1024u * 1024u || outBytes > 4u * 1024u * 1024u) return;
        std::vector<uint8_t> inBuf(static_cast<size_t>(inBytes));
        std::vector<uint8_t> outBuf(static_cast<size_t>(outBytes), 0x80u);
        tb.mem_.readBytes(src, inBuf.data(), static_cast<uint32_t>(inBytes));
        uint8_t inSt[MacAudio::MACE_STATE_BLOCK_SIZE]{}, outSt[MacAudio::MACE_STATE_BLOCK_SIZE]{};
        if (inStPtr) tb.mem_.readBytes(inStPtr, inSt, sizeof(inSt));
        MacAudio::exp1to6(inBuf.data(), outBuf.data(), cnt,
                          inStPtr ? inSt : nullptr, outStPtr ? outSt : nullptr,
                          numCh, whichCh);
        tb.mem_.writeBytes(dst, outBuf.data(), static_cast<uint32_t>(outBytes));
        if (outStPtr) tb.mem_.writeBytes(outStPtr, outSt, sizeof(outSt));
    });

    // ---- Sound Manager (backed by MacAudio!) ----
    reg("SndNewChannel", [](PPCToolbox& tb) {
        uint32_t chPtrOut = tb.argU32(0);
        uint32_t userRoutine = tb.argU32(3);
        uint32_t ch = (chPtrOut && tb.mem_.read32(chPtrOut)) ? tb.mem_.read32(chPtrOut) : tb.mem_.newPtr(128u, true);
        if (chPtrOut) tb.mem_.write32(chPtrOut, ch);
        tb.sndChannels_[ch] = tb.nextSndChannelId_++;
        if (userRoutine) tb.sndCallbacks_[ch] = userRoutine;
        tb.retI16(0);
    });
    reg("SndDisposeChannel", [](PPCToolbox& tb) {
        uint32_t ch = tb.argU32(0);
        tb.doubleBufStreams_.erase(ch);
        tb.sndCallbacks_.erase(ch);
        auto it = tb.sndChannels_.find(ch);
        if (it != tb.sndChannels_.end()) {
            if (tb.audio_) tb.audio_->stopChannel(it->second);
            tb.sndChannels_.erase(it);
        }
        tb.retI16(0);
    });
    reg("SndPlay", [](PPCToolbox& tb) {
        uint32_t ch = tb.argU32(0), sndH = tb.argU32(1);
        if (tb.audio_ && sndH) {
            uint32_t sz = tb.mem_.getHandleSize(sndH), p = tb.mem_.derefHandle(sndH);
            if (p && sz > 0u) {
                std::vector<uint8_t> raw(sz);
                tb.mem_.readBytes(p, raw.data(), sz);
                int chId = tb.sndChannels_.count(ch) ? tb.sndChannels_[ch] : 0;
                tb.audio_->playSndResource(raw.data(), raw.size(), chId);
            }
        }
        tb.retI16(0);
    });
    reg("SndPlayDoubleBuffer", [](PPCToolbox& tb) {
        uint32_t ch = tb.argU32(0), params = tb.argU32(1);
        if (!params) { tb.retI16(-50); return; }
        int chId = 0;
        auto it = tb.sndChannels_.find(ch);
        if (it != tb.sndChannels_.end()) {
            chId = it->second;
        } else {
            chId = tb.nextSndChannelId_++;
            tb.sndChannels_[ch] = chId;
        }
        PPCDoubleBufStream s;
        s.chanPtr       = ch;
        s.channelId     = chId;
        s.numChannels   = std::max(1, static_cast<int>(static_cast<int16_t>(tb.mem_.read16(params + 0u))));
        s.sampleSize    = (tb.mem_.read16(params + 2u) == 16u) ? 16 : 8;
        uint32_t rateFx = tb.mem_.read32(params + 8u);
        s.sampleRate    = rateFx ? (static_cast<double>(rateFx) / 65536.0) : 22254.54545;
        s.bufPtr[0]     = tb.mem_.read32(params + 12u);
        s.bufPtr[1]     = tb.mem_.read32(params + 16u);
        s.doubleBackUPP = tb.mem_.read32(params + 20u);
        s.curBuf        = 0;
        s.active        = (s.bufPtr[0] != 0u || s.bufPtr[1] != 0u);
        if (tb.audio_) tb.audio_->stopStream(chId);
        tb.doubleBufStreams_[ch] = s;
        if (s.active) tb.pumpDoubleBufferStream(tb.doubleBufStreams_[ch]);
        tb.retI16(0);
    });
    reg("SndDoCommand", [](PPCToolbox& tb) {
        uint32_t ch = tb.argU32(0), cmdPtr = tb.argU32(1);
        if (cmdPtr) {
            uint16_t cmd = tb.mem_.read16(cmdPtr) & 0x7FFFu;
            uint16_t p1  = tb.mem_.read16(cmdPtr + 2u);
            uint32_t p2  = tb.mem_.read32(cmdPtr + 4u);
            int chId = tb.sndChannels_.count(ch) ? tb.sndChannels_[ch] : 0;
            if ((cmd == 80u || cmd == 81u) && p2 && tb.audio_) { // soundCmd / bufferCmd
                uint32_t samplePtr = tb.mem_.read32(p2);
                uint32_t f1        = tb.mem_.read32(p2 + 4u);
                uint8_t  encode    = tb.mem_.read8(p2 + 20u);
                if (encode == 0xFFu) { // extSH (64-byte header)
                    uint32_t nCh   = std::max<uint32_t>(1u, f1);
                    uint32_t nFrm  = tb.mem_.read32(p2 + 22u);
                    uint16_t bits  = tb.mem_.read16(p2 + 48u);
                    uint32_t bSize = nFrm * nCh * (bits == 16u ? 2u : 1u);
                    if (bSize > 0u && bSize <= 4u * 1024u * 1024u) {
                        std::vector<uint8_t> full(64u + bSize);
                        tb.mem_.readBytes(p2, full.data(), 64u);
                        full[0] = full[1] = full[2] = full[3] = 0; // inline sample data
                        uint32_t dataSrc = samplePtr ? samplePtr : (p2 + 64u);
                        tb.mem_.readBytes(dataSrc, full.data() + 64u, bSize);
                        tb.audio_->playSoundHeader(full.data(), full.size(), chId);
                    }
                } else if (encode == 0xFEu) { // cmpSH (64-byte header)
                    uint32_t nCh  = std::max<uint32_t>(1u, f1);
                    uint32_t nFrm = tb.mem_.read32(p2 + 22u);
                    uint32_t bSize = std::min<uint32_t>(nFrm * nCh * 2u, 4u * 1024u * 1024u);
                    if (bSize > 0u) {
                        std::vector<uint8_t> full(64u + bSize);
                        tb.mem_.readBytes(p2, full.data(), 64u);
                        full[0] = full[1] = full[2] = full[3] = 0;
                        uint32_t dataSrc = samplePtr ? samplePtr : (p2 + 64u);
                        tb.mem_.readBytes(dataSrc, full.data() + 64u, bSize);
                        tb.audio_->playSoundHeader(full.data(), full.size(), chId);
                    }
                } else if (f1 > 0u && f1 <= 4u * 1024u * 1024u) { // stdSH (22-byte header)
                    std::vector<uint8_t> full(22u + f1);
                    tb.mem_.readBytes(p2, full.data(), 22u);
                    full[0] = full[1] = full[2] = full[3] = 0;
                    uint32_t dataSrc = samplePtr ? samplePtr : (p2 + 22u);
                    tb.mem_.readBytes(dataSrc, full.data() + 22u, f1);
                    tb.audio_->playSoundHeader(full.data(), full.size(), chId);
                }
            } else if (cmd == 3u || cmd == 4u) { // flushCmd / quietCmd
                auto dit = tb.doubleBufStreams_.find(ch);
                if (dit != tb.doubleBufStreams_.end()) dit->second.active = false;
                if (tb.audio_) tb.audio_->stopChannel(chId);
            } else if (cmd == 43u && tb.audio_) { // ampCmd (param1 = 0..255)
                tb.audio_->setChannelVolume(chId, static_cast<float>(std::min<uint16_t>(p1, 255u)) / 255.0f);
            } else if (cmd == 46u && tb.audio_) { // volumeCmd (param2 = (right16<<16)|left16, 0x100=1.0)
                float l = static_cast<float>(p2 & 0xFFFFu) / 256.0f;
                float r = static_cast<float>((p2 >> 16) & 0xFFFFu) / 256.0f;
                tb.audio_->setChannelVolume(chId, std::min(1.5f, 0.5f * (l + r)));
            } else if (cmd == 13u) { // callBackCmd
                auto cit = tb.sndCallbacks_.find(ch);
                if (cit != tb.sndCallbacks_.end()) {
                    uint32_t tvec = tb.resolveUPPToTVector(cit->second);
                    if (tvec) {
                        uint32_t cbArgs[2] = {ch, cmdPtr};
                        tb.cpu_.callTVector(tvec, cbArgs, 2u, 1000000u);
                    }
                }
            }
        }
        tb.retI16(0);
    });
    reg("SndDoImmediate", handlerTable_["SndDoCommand"]);
    reg("SndChannelStatus", [](PPCToolbox& tb) {
        // SCStatus (Sound.h): scStartTime@0, scEndTime@4, scCurrentTime@8 (UnsignedFixed),
        // scChannelBusy@12, scChannelDisposed@13, scChannelPaused@14, scUnused@15 (Boolean),
        // scChannelAttributes@16 (initMono/initStereo...), scCPULoad@20
        uint32_t ch = tb.argU32(0), statusPtr = tb.argU32(2);
        int16_t len = tb.argI16(1);
        if (!statusPtr || len < 24) { tb.retI16(-50); return; } // paramErr
        tb.mem_.zeroBytes(statusPtr, 24u);
        bool known = tb.sndChannels_.count(ch) != 0u;
        int chId = known ? tb.sndChannels_[ch] : 0;
        bool busy = tb.audio_ ? tb.audio_->isChannelBusy(chId) : false;
        uint32_t attrs = 0x0080u; // initMono
        auto dit = tb.doubleBufStreams_.find(ch);
        if (dit != tb.doubleBufStreams_.end()) {
            if (dit->second.active) busy = true;
            if (dit->second.numChannels >= 2) attrs = 0x00C0u; // initStereo
        }
        tb.mem_.write8(statusPtr + 12u, busy ? 1u : 0u);
        tb.mem_.write8(statusPtr + 13u, known ? 0u : 1u);
        tb.mem_.write32(statusPtr + 16u, attrs);
        tb.retI16(0);
    });
    reg("SndSoundManagerVersion", [](PPCToolbox& tb) { tb.retU32(0x03208000u); }); // 3.2

    // ---- SoundLib SoundConverter (Sound Manager 3.x): raw/twos/MAC3/MAC6/ima4 -> raw/twos PCM ----
    // SoundComponentData = {flags@0, format@4, numChannels@8, sampleSize@10, sampleRate@12, sampleCount@16, buffer@20}
    struct SCHelper {
        enum : int16_t { kBadFormat = -206, kInvalidComponentID = -3000, kBadComponentSelector = static_cast<int16_t>(0x8002) };
        static MacAudio::SoundFormat readFmt(PPCToolbox& tb, uint32_t p) {
            MacAudio::SoundFormat f;
            if (!p) return f;
            f.format      = tb.mem_.read32(p + 4u);
            f.numChannels = tb.mem_.read16(p + 8u);
            f.sampleSize  = tb.mem_.read16(p + 10u);
            f.sampleRate  = tb.mem_.read32(p + 12u);
            if (f.format == fourCC("NONE")) f.format = fourCC("raw ");
            if (f.sampleSize == 0) f.sampleSize = 8;
            if (f.numChannels == 0) f.numChannels = 1;
            return f;
        }
        static MacAudio::SoundConverterState* find(PPCToolbox& tb, uint32_t sc) {
            auto it = tb.soundConverters_.find(sc);
            return it == tb.soundConverters_.end() ? nullptr : &it->second;
        }
    };
    reg("SoundConverterOpen", [](PPCToolbox& tb) {
        uint32_t inP = tb.argU32(0), outP = tb.argU32(1), scPtr = tb.argU32(2);
        MacAudio::SoundConverterState st;
        st.in  = SCHelper::readFmt(tb, inP);
        st.out = SCHelper::readFmt(tb, outP);
        if (!inP || !outP || !MacAudio::soundConverterSupports(st.in, st.out)) {
            if (scPtr) tb.mem_.write32(scPtr, 0u);
            tb.retI16(SCHelper::kBadFormat);
            return;
        }
        uint32_t ref = tb.nextSoundConverter_++;
        tb.soundConverters_[ref] = st;
        if (scPtr) tb.mem_.write32(scPtr, ref);
        tb.retI16(0);
    });
    reg("SoundConverterClose", [](PPCToolbox& tb) {
        tb.retI16(tb.soundConverters_.erase(tb.argU32(0)) ? 0 : SCHelper::kInvalidComponentID);
    });
    reg("SoundConverterGetBufferSizes", [](PPCToolbox& tb) {
        auto* st = SCHelper::find(tb, tb.argU32(0));
        if (!st) { tb.retI16(SCHelper::kInvalidComponentID); return; }
        uint32_t target = tb.argU32(1);
        size_t spf = 1, bpf = 1;
        MacAudio::soundFormatPacketInfo(st->in, spf, bpf);
        size_t frames = bpf ? target / bpf : 0;
        double ratio = (st->in.sampleRate && st->out.sampleRate)
                           ? static_cast<double>(st->out.sampleRate) / st->in.sampleRate : 1.0;
        size_t outSamples = static_cast<size_t>(std::ceil(static_cast<double>(frames * spf) * ratio)) + 1u;
        size_t outBytes = outSamples * st->out.numChannels * (st->out.sampleSize == 16 ? 2u : 1u);
        if (uint32_t p = tb.argU32(2)) tb.mem_.write32(p, static_cast<uint32_t>(frames));
        if (uint32_t p = tb.argU32(3)) tb.mem_.write32(p, static_cast<uint32_t>(frames * bpf));
        if (uint32_t p = tb.argU32(4)) tb.mem_.write32(p, static_cast<uint32_t>(outBytes));
        tb.retI16(0);
    });
    reg("SoundConverterBeginConversion", [](PPCToolbox& tb) {
        auto* st = SCHelper::find(tb, tb.argU32(0));
        if (!st) { tb.retI16(SCHelper::kInvalidComponentID); return; }
        st->begun = true;
        st->maceState.clear();
        st->ratePhase = 0.0;
        tb.retI16(0);
    });
    reg("SoundConverterConvertBuffer", [](PPCToolbox& tb) {
        auto* st = SCHelper::find(tb, tb.argU32(0));
        if (!st) { tb.retI16(SCHelper::kInvalidComponentID); return; }
        uint32_t inPtr = tb.argU32(1), inFrames = tb.argU32(2), outPtr = tb.argU32(3);
        uint32_t outFramesP = tb.argU32(4), outBytesP = tb.argU32(5);
        size_t spf = 1, bpf = 1;
        MacAudio::soundFormatPacketInfo(st->in, spf, bpf);
        size_t inBytes = static_cast<size_t>(inFrames) * bpf;
        if ((!inPtr && inBytes) || inBytes > 0x00400000u) { tb.retI16(-50); return; }
        std::vector<uint8_t> in(inBytes), out;
        if (inBytes) tb.mem_.readBytes(inPtr, in.data(), static_cast<uint32_t>(inBytes));
        size_t outFrames = 0;
        if (!MacAudio::soundConvertBuffer(*st, in.data(), inFrames, out, outFrames)) { tb.retI16(SCHelper::kBadFormat); return; }
        if (outPtr && !out.empty()) tb.mem_.writeBytes(outPtr, out.data(), static_cast<uint32_t>(out.size()));
        if (outFramesP) tb.mem_.write32(outFramesP, static_cast<uint32_t>(outFrames));
        if (outBytesP) tb.mem_.write32(outBytesP, static_cast<uint32_t>(out.size()));
        tb.retI16(0);
    });
    reg("SoundConverterEndConversion", [](PPCToolbox& tb) {
        auto* st = SCHelper::find(tb, tb.argU32(0));
        if (!st) { tb.retI16(SCHelper::kInvalidComponentID); return; }
        st->begun = false; // conversion is packet-exact: no buffered tail
        if (uint32_t p = tb.argU32(2)) tb.mem_.write32(p, 0u);
        if (uint32_t p = tb.argU32(3)) tb.mem_.write32(p, 0u);
        tb.retI16(0);
    });
    reg("SoundConverterGetInfo", [](PPCToolbox& tb) {
        auto* st = SCHelper::find(tb, tb.argU32(0));
        if (!st) { tb.retI16(SCHelper::kInvalidComponentID); return; }
        uint32_t what = tb.argU32(1), infoPtr = tb.argU32(2);
        if (what == fourCC("cmpi") && infoPtr) { // samples / bytes per packet
            size_t spf = 1, bpf = 1;
            MacAudio::soundFormatPacketInfo(st->in, spf, bpf);
            tb.mem_.write32(infoPtr + 0u, static_cast<uint32_t>(spf));
            tb.mem_.write32(infoPtr + 4u, static_cast<uint32_t>(bpf));
            tb.retI16(0);
            return;
        }
        tb.retI16(SCHelper::kBadComponentSelector);
    });
    reg("SoundConverterSetInfo", [](PPCToolbox& tb) {
        tb.retI16(SCHelper::find(tb, tb.argU32(0)) ? SCHelper::kBadComponentSelector : SCHelper::kInvalidComponentID);
    });
    reg("SndGetSysBeepState", [](PPCToolbox& tb) {
        if (tb.argU32(0)) tb.mem_.write16(tb.argU32(0), static_cast<uint16_t>(tb.sysBeepState_));
    });
    reg("SndSetSysBeepState", [](PPCToolbox& tb) {
        tb.sysBeepState_ = tb.argI16(0);
        tb.retI16(0);
    });
    reg("GetDefaultOutputVolume", [](PPCToolbox& tb) {
        if (tb.argU32(0)) tb.mem_.write32(tb.argU32(0), tb.outputVolume_);
        tb.retI16(0);
    });
    reg("SetDefaultOutputVolume", [](PPCToolbox& tb) {
        tb.outputVolume_ = tb.argU32(0);
        if (tb.audio_) {
            float l = static_cast<float>(tb.outputVolume_ & 0xFFFFu) / 256.0f;
            float r = static_cast<float>((tb.outputVolume_ >> 16) & 0xFFFFu) / 256.0f;
            tb.audio_->setVolume(std::clamp(0.5f * (l + r), 0.0f, 1.0f));
        }
        tb.retI16(0);
    });
    reg("GetSysBeepVolume", [](PPCToolbox& tb) {
        if (tb.argU32(0)) tb.mem_.write32(tb.argU32(0), tb.sysBeepVolume_);
        tb.retI16(0);
    });
    reg("SetSysBeepVolume", [](PPCToolbox& tb) {
        tb.sysBeepVolume_ = tb.argU32(0);
        tb.retI16(0);
    });

    // ---- AppearanceLib Platinum Controls, Theme Drawing & Window/Control 2.0 ----
    reg("RegisterAppearanceClient", [](PPCToolbox& tb) { tb.appearanceRegistered_ = true; tb.retI16(0); });
    reg("UnregisterAppearanceClient", [](PPCToolbox& tb) { tb.appearanceRegistered_ = false; tb.retI16(0); });
    reg("IsAppearanceClient", [](PPCToolbox& tb) { tb.retBool(tb.appearanceRegistered_); });
    reg("GetThemeMetric", [](PPCToolbox& tb) {
        uint32_t metric = tb.argU32(0);
        uint32_t outPtr = tb.argU32(1);
        int32_t val = 16;
        switch (metric) {
            case 0:  val = 16; break; // kThemeMetricScrollBarWidth
            case 1:  val = 12; break; // kThemeMetricSmallScrollBarWidth
            case 2:  val = 12; break; // kThemeMetricCheckBoxHeight
            case 3:  val = 12; break; // kThemeMetricRadioButtonHeight
            case 6:  val = 20; break; // kThemeMetricPushButtonHeight
            case 7:  val = 19; break; // kThemeMetricTitleBarControlsHeight
            case 8:  val = 2;  break; // kThemeMetricFocusRectOutset
            case 9:  val = 4;  break; // kThemeMetricEditTextWhitespace
            case 10: val = 2;  break; // kThemeMetricEditTextFrameOutset
            case 11: val = 1;  break; // kThemeMetricListBoxFrameOutset
            default: val = 16; break;
        }
        if (outPtr) tb.mem_.write32(outPtr, static_cast<uint32_t>(val));
        tb.retI32(0);
    });
    reg("GetThemeBrushAsColor", [](PPCToolbox& tb) {
        int16_t brush = tb.argI16(0);
        uint32_t outColor = tb.argU32(3);
        MacRGB16 rgb{0xDDDD, 0xDDDD, 0xDDDD}; // Classic Platinum gray
        switch (brush) {
            case 1:  case 3:  rgb = {0xDDDD, 0xDDDD, 0xDDDD}; break; // Dialog / Alert active bg
            case 2:  case 4:  rgb = {0xEEEE, 0xEEEE, 0xEEEE}; break; // Dialog inactive bg
            case 5:           rgb = {0xE4E4, 0xE4E4, 0xF0F0}; break; // Window header active
            case 6:           rgb = {0xF2F2, 0xF2F2, 0xF6F6}; break; // Window header inactive
            case 15:          rgb = {0xFFFF, 0xFFFF, 0xFFFF}; break; // Document white
            case 16:          rgb = {0x0000, 0x0000, 0x0000}; break; // Black
            case 17:          rgb = {0x6666, 0x9999, 0xFFFF}; break; // Focus accent blue
            default:          rgb = {0xDDDD, 0xDDDD, 0xDDDD}; break;
        }
        if (outColor) writeMacRGB(tb.mem_, outColor, rgb);
        tb.retI32(0);
    });
    reg("SetThemePen", [](PPCToolbox& tb) {
        int16_t brush = tb.argI16(0);
        MacRGB16 c = (brush == 16) ? MacRGB16{0, 0, 0} : MacRGB16{0x4444, 0x4444, 0x5555};
        tb.cqd_.setRGBForeColor(tb.currentPort_, c);
        tb.retI32(0);
    });
    reg("SetThemeBackground", [](PPCToolbox& tb) {
        int16_t brush = tb.argI16(0);
        MacRGB16 c = (brush == 15) ? MacRGB16{0xFFFF, 0xFFFF, 0xFFFF} : MacRGB16{0xDDDD, 0xDDDD, 0xDDDD};
        tb.cqd_.setRGBBackColor(tb.currentPort_, c);
        tb.retI32(0);
    });
    reg("SetThemeWindowBackground", [](PPCToolbox& tb) {
        uint32_t win = tb.argU32(0);
        int16_t brush = tb.argI16(1);
        MacRGB16 c = (brush == 15) ? MacRGB16{0xFFFF, 0xFFFF, 0xFFFF} : MacRGB16{0xDDDD, 0xDDDD, 0xDDDD};
        if (win) tb.cqd_.setRGBBackColor(win, c);
        tb.retI32(0);
    });
    reg("DrawThemeWindowHeader", [](PPCToolbox& tb) {
        MacRect r = tb.mem_.readRect(tb.argU32(0));
        uint32_t state = tb.argU32(1); // 1 = active
        GrafState saved = tb.qd_.state();
        tb.qd_.penNormal();
        tb.qd_.fillRectRGB(r, (state == 1u) ? RGBColor{221, 221, 228} : RGBColor{238, 238, 242});
        tb.qd_.setForeColor({255, 255, 255});
        tb.qd_.moveTo(r.left, r.top); tb.qd_.lineTo(static_cast<int16_t>(r.right - 1), r.top);
        tb.qd_.setForeColor({80, 80, 96});
        tb.qd_.moveTo(r.left, static_cast<int16_t>(r.bottom - 1));
        tb.qd_.lineTo(static_cast<int16_t>(r.right - 1), static_cast<int16_t>(r.bottom - 1));
        tb.qd_.state() = saved;
        tb.retI32(0);
    });
    reg("DrawThemePlacard", [](PPCToolbox& tb) {
        MacRect r = tb.mem_.readRect(tb.argU32(0));
        uint32_t state = tb.argU32(1);
        GrafState saved = tb.qd_.state();
        tb.qd_.penNormal();
        tb.qd_.fillRectRGB(r, (state == 1u) ? RGBColor{224, 224, 232} : RGBColor{240, 240, 244});
        tb.qd_.setForeColor({0, 0, 0});
        tb.qd_.frameRect(r);
        tb.qd_.setForeColor({255, 255, 255});
        tb.qd_.moveTo(static_cast<int16_t>(r.left + 1), static_cast<int16_t>(r.top + 1));
        tb.qd_.lineTo(static_cast<int16_t>(r.right - 2), static_cast<int16_t>(r.top + 1));
        tb.qd_.state() = saved;
        tb.retI32(0);
    });
    reg("DrawThemeButton", [](PPCToolbox& tb) {
        MacRect r = tb.mem_.readRect(tb.argU32(0));
        uint16_t kind = tb.argU16(1);
        uint32_t infoPtr = tb.argU32(2);
        bool pressed = false;
        bool checked = false;
        if (infoPtr) {
            uint32_t state = tb.mem_.read32(infoPtr + 0u);
            uint16_t val   = tb.mem_.read16(infoPtr + 4u);
            pressed = (state == 2u || state == 3u);
            checked = (val != 0u);
        }
        if (kind == 1u || kind == 2u) { // checkbox / radio
            tb.qd_.drawCheckbox(r.left, r.top, "", checked);
        } else {
            tb.qd_.drawButton(r, "", false, pressed);
        }
        tb.retI32(0);
    });
    reg("DrawThemeListBoxFrame", [](PPCToolbox& tb) {
        MacRect r = tb.mem_.readRect(tb.argU32(0));
        GrafState saved = tb.qd_.state();
        tb.qd_.penNormal();
        tb.qd_.setForeColor({0, 0, 0});
        tb.qd_.frameRect(r);
        tb.qd_.state() = saved;
        tb.retI32(0);
    });
    reg("DrawThemeFocusRect", [](PPCToolbox& tb) {
        MacRect r = tb.mem_.readRect(tb.argU32(0));
        bool hasFocus = tb.argBool(1);
        GrafState saved = tb.qd_.state();
        tb.qd_.penNormal();
        tb.qd_.state().penW = 2; tb.qd_.state().penH = 2;
        tb.qd_.setForeColor(hasFocus ? RGBColor{102, 153, 255} : RGBColor{221, 221, 221});
        MacRect outer = {static_cast<int16_t>(r.top - 2), static_cast<int16_t>(r.left - 2),
                         static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)};
        tb.qd_.frameRect(outer);
        tb.qd_.state() = saved;
        tb.retI32(0);
    });
    reg("DrawThemeSeparator", [](PPCToolbox& tb) {
        MacRect r = tb.mem_.readRect(tb.argU32(0));
        GrafState saved = tb.qd_.state();
        tb.qd_.penNormal();
        tb.qd_.setForeColor({136, 136, 148});
        tb.qd_.moveTo(r.left, r.top); tb.qd_.lineTo(static_cast<int16_t>(r.right - 1), r.top);
        tb.qd_.setForeColor({255, 255, 255});
        tb.qd_.moveTo(r.left, static_cast<int16_t>(r.top + 1)); tb.qd_.lineTo(static_cast<int16_t>(r.right - 1), static_cast<int16_t>(r.top + 1));
        tb.qd_.state() = saved;
        tb.retI32(0);
    });
    reg("DrawThemePrimaryGroup", [](PPCToolbox& tb) {
        MacRect r = tb.mem_.readRect(tb.argU32(0));
        GrafState saved = tb.qd_.state();
        tb.qd_.penNormal();
        tb.qd_.setForeColor({136, 136, 148});
        tb.qd_.frameRect(r);
        tb.qd_.state() = saved;
        tb.retI32(0);
    });
    reg("CreateRootControl", [](PPCToolbox& tb) {
        uint32_t win = tb.argU32(0); uint32_t outPtr = tb.argU32(1);
        auto* w = tb.findWindow(win);
        if (!w) { tb.retI16(-5600); return; }
        if (!w->rootControl) {
            PPCControl root;
            root.windowPtr = win;
            root.rect      = {0, 0, static_cast<int16_t>(w->contentRect.height()),
                              static_cast<int16_t>(w->contentRect.width())};
            root.visible   = false;
            root.procID    = 1024; // root container
            root.handle    = tb.mem_.newHandle(48u, true);
            tb.syncControlRecordToRam(root);
            w->rootControl = root.handle;
            tb.controls_.push_back(std::move(root));
        }
        if (outPtr) tb.mem_.write32(outPtr, w->rootControl);
        tb.retI16(0);
    });
    reg("GetRootControl", [](PPCToolbox& tb) {
        auto* w = tb.findWindow(tb.argU32(0));
        uint32_t outPtr = tb.argU32(1);
        if (outPtr) tb.mem_.write32(outPtr, w ? w->rootControl : 0u);
        tb.retI16((w && w->rootControl) ? 0 : -30580);
    });
    reg("EmbedControl", [](PPCToolbox& tb) {
        auto* child = tb.findControlByHandle(tb.argU32(0));
        uint32_t container = tb.argU32(1);
        if (child) { child->parentControl = container; tb.retI16(0); }
        else       { tb.retI16(-30580); }
    });
    reg("SetControlVisibility", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) {
            c->visible = tb.argBool(1);
            tb.syncControlRecordToRam(*c);
            if (c->visible && tb.argBool(2)) tb.drawControl(*c);
            tb.retI16(0);
        } else { tb.retI16(-30580); }
    });
    reg("IsControlVisible", [](PPCToolbox& tb) {
        auto* c = tb.findControlByHandle(tb.argU32(0));
        tb.retBool(c ? c->visible : false);
    });
    reg("ActivateControl", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) {
            c->active = true; if (c->hilite == 255) c->hilite = 0;
            tb.syncControlRecordToRam(*c); tb.drawControl(*c);
            tb.retI16(0);
        } else { tb.retI16(-30580); }
    });
    reg("DeactivateControl", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0))) {
            c->active = false; c->hilite = 255;
            tb.syncControlRecordToRam(*c); tb.drawControl(*c);
            tb.retI16(0);
        } else { tb.retI16(-30580); }
    });
    reg("IsControlActive", [](PPCToolbox& tb) {
        auto* c = tb.findControlByHandle(tb.argU32(0));
        tb.retBool(c ? (c->active && c->hilite != 255) : false);
    });
    reg("GetControlBounds", [](PPCToolbox& tb) {
        auto* c = tb.findControlByHandle(tb.argU32(0));
        uint32_t outRect = tb.argU32(1);
        if (c && outRect) tb.mem_.writeRect(outRect, c->rect);
        tb.retU32(outRect);
    });
    reg("SetControlBounds", [](PPCToolbox& tb) {
        if (auto* c = tb.findControlByHandle(tb.argU32(0)); c && tb.argU32(1)) {
            c->rect = tb.mem_.readRect(tb.argU32(1));
            tb.syncControlRecordToRam(*c);
        }
    });
    reg("GetControlData", [](PPCToolbox& tb) {
        if (tb.argU32(5)) tb.mem_.write32(tb.argU32(5), 0u);
        tb.retI16(0);
    });
    reg("SetControlData", [](PPCToolbox& tb) { tb.retI16(0); });
    reg("IsWindowCollapsed", [](PPCToolbox& tb) {
        auto* w = tb.findWindow(tb.argU32(0));
        tb.retBool(w ? w->collapsed : false);
    });
    reg("CollapseWindow", [](PPCToolbox& tb) {
        if (auto* w = tb.findWindow(tb.argU32(0))) {
            w->collapsed = tb.argBool(1);
            if (w->visible) tb.drawWindowChrome(*w, tb.frontWindow() == w, false);
            tb.retI32(0);
        } else { tb.retI32(-5600); }
    });
    reg("SetWindowProxyCreatorAndType", [](PPCToolbox& tb) { tb.retI32(0); });
    // ---- PowerPC AppleEvents Core ----
    reg("AEInstallEventHandler", [](PPCToolbox& tb) {
        uint32_t evClass = tb.argU32(0), evID = tb.argU32(1);
        uint64_t k = (static_cast<uint64_t>(evClass) << 32) | evID;
        tb.aeHandlers_[k] = {tb.argU32(2), tb.argU32(3)};
        if (evClass == fourCC("aevt") && evID == fourCC("oapp") && !tb.oappPosted_) {
            tb.oappPosted_ = true;
            PPCEvent ev;
            ev.what    = 23; // kHighLevelEvent
            ev.message = evClass;
            ev.when    = tb.ticks_;
            ev.where   = {static_cast<int16_t>((evID >> 16) & 0xFFFFu), static_cast<int16_t>(evID & 0xFFFFu)};
            ev.modifiers = 0x0080;
            tb.events_.push_front(ev);
        }
        tb.retI16(0);
    });
    reg("AERemoveEventHandler", [](PPCToolbox& tb) {
        uint64_t k = (static_cast<uint64_t>(tb.argU32(0)) << 32) | tb.argU32(1);
        tb.aeHandlers_.erase(k);
        tb.retI16(0);
    });
    reg("AEGetEventHandler", [](PPCToolbox& tb) {
        uint64_t k = (static_cast<uint64_t>(tb.argU32(0)) << 32) | tb.argU32(1);
        auto it = tb.aeHandlers_.find(k);
        if (it == tb.aeHandlers_.end()) { tb.retI16(-1717); return; } // errAEHandlerNotFound
        if (tb.argU32(2)) tb.mem_.write32(tb.argU32(2), it->second.first);
        if (tb.argU32(3)) tb.mem_.write32(tb.argU32(3), it->second.second);
        tb.retI16(0);
    });
    reg("AECreateDesc", [](PPCToolbox& tb) {
        PPCAppleEventDesc d;
        d.descType = tb.argU32(0);
        uint32_t p = tb.argU32(1), sz = tb.argU32(2);
        if (p && sz > 0u) { d.data.resize(sz); tb.mem_.readBytes(p, d.data.data(), sz); }
        tb.allocAEDesc(d, tb.argU32(3));
        tb.retI16(0);
    });
    reg("AECreateAppleEvent", [](PPCToolbox& tb) {
        PPCAppleEventDesc ev;
        ev.descType = fourCC("aevt");
        uint32_t evClass = tb.argU32(0), evID = tb.argU32(1);
        PPCAppleEventDesc pCl; pCl.descType = fourCC("type"); pCl.data = {
            static_cast<uint8_t>(evClass >> 24), static_cast<uint8_t>(evClass >> 16),
            static_cast<uint8_t>(evClass >> 8),  static_cast<uint8_t>(evClass)};
        PPCAppleEventDesc pId; pId.descType = fourCC("type"); pId.data = {
            static_cast<uint8_t>(evID >> 24), static_cast<uint8_t>(evID >> 16),
            static_cast<uint8_t>(evID >> 8),  static_cast<uint8_t>(evID)};
        ev.params[fourCC("evcl")] = std::move(pCl);
        ev.params[fourCC("evid")] = std::move(pId);
        tb.allocAEDesc(ev, tb.argU32(5));
        tb.retI16(0);
    });
    reg("AEPutParamPtr", [](PPCToolbox& tb) {
        uint32_t evPtr = tb.argU32(0), kw = tb.argU32(1), tc = tb.argU32(2), dp = tb.argU32(3), sz = tb.argU32(4);
        if (!evPtr) { tb.retI16(-1704); return; }
        uint32_t dh = tb.mem_.read32(evPtr + 4u);
        auto it = tb.aeDescs_.find(dh);
        if (it == tb.aeDescs_.end()) { tb.retI16(-1704); return; }
        PPCAppleEventDesc pd; pd.descType = tc;
        if (dp && sz > 0u) { pd.data.resize(sz); tb.mem_.readBytes(dp, pd.data.data(), sz); }
        it->second.params[kw] = std::move(pd);
        tb.retI16(0);
    });
    reg("AEGetParamPtr", [](PPCToolbox& tb) {
        uint32_t evPtr = tb.argU32(0), kw = tb.argU32(1);
        uint32_t typeOut = tb.argU32(3), dataOut = tb.argU32(4), maxSz = tb.argU32(5), actOut = tb.argU32(6);
        if (!evPtr) { tb.retI16(-1701); return; }
        auto it = tb.aeDescs_.find(tb.mem_.read32(evPtr + 4u));
        if (it == tb.aeDescs_.end()) { tb.retI16(-1701); return; }
        auto pit = it->second.params.find(kw);
        if (pit == it->second.params.end()) { tb.retI16(-1701); return; } // errAEDescNotFound
        const auto& pd = pit->second;
        if (typeOut) tb.mem_.write32(typeOut, pd.descType);
        uint32_t n = std::min<uint32_t>(static_cast<uint32_t>(pd.data.size()), maxSz);
        if (dataOut && n > 0u) tb.mem_.writeBytes(dataOut, pd.data.data(), n);
        if (actOut) tb.mem_.write32(actOut, static_cast<uint32_t>(pd.data.size()));
        tb.retI16(0);
    });
    reg("AEGetParamDesc", [](PPCToolbox& tb) {
        uint32_t evPtr = tb.argU32(0), kw = tb.argU32(1), resPtr = tb.argU32(3);
        if (!evPtr || !resPtr) { tb.retI16(-1701); return; }
        auto it = tb.aeDescs_.find(tb.mem_.read32(evPtr + 4u));
        if (it == tb.aeDescs_.end()) { tb.retI16(-1701); return; }
        auto pit = it->second.params.find(kw);
        if (pit == it->second.params.end()) { tb.retI16(-1701); return; }
        tb.allocAEDesc(pit->second, resPtr);
        tb.retI16(0);
    });
    reg("AECountItems", [](PPCToolbox& tb) {
        uint32_t listPtr = tb.argU32(0), cntPtr = tb.argU32(1);
        if (!listPtr || !cntPtr) { tb.retI16(-1704); return; }
        auto it = tb.aeDescs_.find(tb.mem_.read32(listPtr + 4u));
        int32_t cnt = (it != tb.aeDescs_.end()) ? static_cast<int32_t>(it->second.items.size()) : 0;
        tb.mem_.write32(cntPtr, static_cast<uint32_t>(cnt));
        tb.retI16(0);
    });
    reg("AEGetNthPtr", [](PPCToolbox& tb) {
        uint32_t listPtr = tb.argU32(0); int32_t idx = tb.argI32(1);
        uint32_t kwOut = tb.argU32(3), tcOut = tb.argU32(4), dp = tb.argU32(5), maxSz = tb.argU32(6), actOut = tb.argU32(7);
        if (!listPtr || idx < 1) { tb.retI16(-1701); return; }
        auto it = tb.aeDescs_.find(tb.mem_.read32(listPtr + 4u));
        if (it == tb.aeDescs_.end() || static_cast<size_t>(idx) > it->second.items.size()) { tb.retI16(-1701); return; }
        const auto& item = it->second.items[static_cast<size_t>(idx - 1)];
        if (kwOut) tb.mem_.write32(kwOut, fourCC("----"));
        if (tcOut) tb.mem_.write32(tcOut, item.descType);
        uint32_t n = std::min<uint32_t>(static_cast<uint32_t>(item.data.size()), maxSz);
        if (dp && n > 0u) tb.mem_.writeBytes(dp, item.data.data(), n);
        if (actOut) tb.mem_.write32(actOut, static_cast<uint32_t>(item.data.size()));
        tb.retI16(0);
    });
    reg("AEDisposeDesc", [](PPCToolbox& tb) {
        uint32_t descPtr = tb.argU32(0);
        if (descPtr) {
            uint32_t dh = tb.mem_.read32(descPtr + 4u);
            if (dh) { tb.aeDescs_.erase(dh); tb.mem_.disposeHandle(dh); }
            tb.mem_.write32(descPtr + 0u, fourCC("null"));
            tb.mem_.write32(descPtr + 4u, 0u);
        }
        tb.retI16(0);
    });
    reg("AEProcessAppleEvent", [](PPCToolbox& tb) {
        uint32_t evtPtr = tb.argU32(0);
        if (!evtPtr) { tb.retI16(-1708); return; }
        uint32_t evClass = tb.mem_.read32(evtPtr + 2u);
        uint32_t evID    = (static_cast<uint32_t>(tb.mem_.read16(evtPtr + 10u)) << 16) |
                            static_cast<uint32_t>(tb.mem_.read16(evtPtr + 12u));
        uint64_t k = (static_cast<uint64_t>(evClass) << 32) | evID;
        auto it = tb.aeHandlers_.find(k);
        if (it == tb.aeHandlers_.end()) { tb.retI16(-1708); return; }
        uint32_t tvec = tb.resolveUPPToTVector(it->second.first);
        if (!tvec) { tb.retI16(-1708); return; }
        uint32_t aeBuf = tb.mem_.newPtr(32u, true);
        uint32_t replyBuf = aeBuf + 16u;
        PPCAppleEventDesc evDesc;
        evDesc.descType = fourCC("aevt");
        PPCAppleEventDesc pCl; pCl.descType = fourCC("type"); pCl.data = {
            static_cast<uint8_t>(evClass >> 24), static_cast<uint8_t>(evClass >> 16),
            static_cast<uint8_t>(evClass >> 8),  static_cast<uint8_t>(evClass)};
        PPCAppleEventDesc pId; pId.descType = fourCC("type"); pId.data = {
            static_cast<uint8_t>(evID >> 24), static_cast<uint8_t>(evID >> 16),
            static_cast<uint8_t>(evID >> 8),  static_cast<uint8_t>(evID)};
        evDesc.params[fourCC("evcl")] = std::move(pCl);
        evDesc.params[fourCC("evid")] = std::move(pId);
        uint32_t evH = tb.allocAEDesc(evDesc, aeBuf);
        PPCAppleEventDesc repDesc; repDesc.descType = fourCC("aevt");
        uint32_t repH = tb.allocAEDesc(repDesc, replyBuf);
        uint32_t cbArgs[3] = {aeBuf, replyBuf, it->second.second};
        int16_t err = static_cast<int16_t>(tb.cpu_.callTVector(tvec, cbArgs, 3u));
        tb.aeDescs_.erase(evH); tb.mem_.disposeHandle(evH);
        tb.aeDescs_.erase(repH); tb.mem_.disposeHandle(repH);
        tb.mem_.disposePtr(aeBuf);
        tb.retI16(err);
    });

    // ---- AppleEvents: lists/records, coercion, duplication & AESend (InterfaceLib parity with 68k Pack8) ----
    struct AEHelper {
        static PPCAppleEventDesc* find(PPCToolbox& tb, uint32_t descPtr) {
            if (!descPtr) return nullptr;
            auto it = tb.aeDescs_.find(tb.mem_.read32(descPtr + 4u));
            return (it != tb.aeDescs_.end()) ? &it->second : nullptr;
        }
        static std::vector<uint8_t> readData(PPCToolbox& tb, uint32_t p, uint32_t sz) {
            std::vector<uint8_t> v;
            if (p && sz > 0u && sz < 16u * 1024u * 1024u) { v.resize(sz); tb.mem_.readBytes(p, v.data(), sz); }
            return v;
        }
        static bool toInt(const PPCAppleEventDesc& d, int64_t& out) {
            const auto& b = d.data;
            if (d.descType == fourCC("shor") && b.size() >= 2) { out = static_cast<int16_t>((b[0] << 8) | b[1]); return true; }
            if ((d.descType == fourCC("long") || d.descType == fourCC("magn")) && b.size() >= 4) {
                uint32_t u = (uint32_t(b[0]) << 24) | (uint32_t(b[1]) << 16) | (uint32_t(b[2]) << 8) | b[3];
                out = d.descType == fourCC("magn") ? static_cast<int64_t>(u) : static_cast<int64_t>(static_cast<int32_t>(u));
                return true;
            }
            if (d.descType == fourCC("bool") && !b.empty()) { out = b[0] ? 1 : 0; return true; }
            if (d.descType == fourCC("true")) { out = 1; return true; }
            if (d.descType == fourCC("fals")) { out = 0; return true; }
            if (d.descType == fourCC("doub") && b.size() >= 8) {
                uint64_t u = 0; for (int i = 0; i < 8; ++i) u = (u << 8) | b[static_cast<size_t>(i)];
                double v; std::memcpy(&v, &u, 8); out = static_cast<int64_t>(std::llround(v)); return true;
            }
            if (d.descType == fourCC("TEXT") && !b.empty()) {
                std::string s(b.begin(), b.end());
                char* ep = nullptr;
                long long v = std::strtoll(s.c_str(), &ep, 10);
                if (ep == s.c_str()) return false;
                while (*ep == ' ') ++ep;
                if (*ep != '\0') return false;
                out = v; return true;
            }
            return false;
        }
        // errAECoercionFail (-1700) when no coercion exists
        static bool coerce(const PPCAppleEventDesc& in, uint32_t to, PPCAppleEventDesc& out) {
            if (to == in.descType || to == fourCC("****")) { out = in; return true; }
            int64_t v = 0;
            if (!toInt(in, v)) return false;
            out = PPCAppleEventDesc{};
            out.descType = to;
            if (to == fourCC("shor")) {
                if (v < INT16_MIN || v > INT16_MAX) return false;
                out.data = {static_cast<uint8_t>((v >> 8) & 0xFF), static_cast<uint8_t>(v & 0xFF)};
            } else if (to == fourCC("long")) {
                if (v < INT32_MIN || v > INT32_MAX) return false;
                uint32_t u = static_cast<uint32_t>(static_cast<int32_t>(v));
                out.data = {static_cast<uint8_t>(u >> 24), static_cast<uint8_t>(u >> 16), static_cast<uint8_t>(u >> 8), static_cast<uint8_t>(u)};
            } else if (to == fourCC("bool")) {
                out.data = {static_cast<uint8_t>(v ? 1 : 0)};
            } else if (to == fourCC("doub")) {
                double dv = static_cast<double>(v); uint64_t u; std::memcpy(&u, &dv, 8);
                for (int i = 7; i >= 0; --i) out.data.push_back(static_cast<uint8_t>((u >> (i * 8)) & 0xFF));
            } else if (to == fourCC("TEXT")) {
                std::string s = std::to_string(v);
                out.data.assign(s.begin(), s.end());
            } else {
                return false;
            }
            return true;
        }
        static int16_t putItem(PPCAppleEventDesc& list, int32_t index, PPCAppleEventDesc item) {
            if (index < 0) return -50; // paramErr
            if (index == 0 || static_cast<size_t>(index) > list.items.size()) list.items.push_back(std::move(item));
            else list.items[static_cast<size_t>(index - 1)] = std::move(item);
            return 0;
        }
        static void writeType(PPCToolbox& tb, uint32_t p, uint32_t v) { if (p) tb.mem_.write32(p, v); }
    };
    reg("AEDuplicateDesc", [](PPCToolbox& tb) {
        uint32_t src = tb.argU32(0), res = tb.argU32(1);
        if (!res) { tb.retI16(-50); return; }
        PPCAppleEventDesc* d = AEHelper::find(tb, src);
        if (!d) {
            tb.mem_.write32(res, src ? tb.mem_.read32(src) : fourCC("null"));
            tb.mem_.write32(res + 4u, 0u);
            tb.retI16(0);
            return;
        }
        PPCAppleEventDesc copy = *d; // deep copy (nested params/items are values)
        tb.allocAEDesc(copy, res);
        tb.retI16(0);
    });
    reg("AECreateList", [](PPCToolbox& tb) {
        PPCAppleEventDesc l;
        l.descType = tb.argBool(2) ? fourCC("reco") : fourCC("list");
        tb.allocAEDesc(l, tb.argU32(3));
        tb.retI16(0);
    });
    reg("AEPutPtr", [](PPCToolbox& tb) {
        PPCAppleEventDesc* l = AEHelper::find(tb, tb.argU32(0));
        if (!l) { tb.retI16(-1704); return; } // errAENotAEDesc
        PPCAppleEventDesc item;
        item.descType = tb.argU32(2);
        item.data = AEHelper::readData(tb, tb.argU32(3), tb.argU32(4));
        tb.retI16(AEHelper::putItem(*l, tb.argI32(1), std::move(item)));
    });
    reg("AEPutDesc", [](PPCToolbox& tb) {
        PPCAppleEventDesc* l = AEHelper::find(tb, tb.argU32(0));
        PPCAppleEventDesc* d = AEHelper::find(tb, tb.argU32(2));
        if (!l) { tb.retI16(-1704); return; }
        PPCAppleEventDesc item;
        if (d) item = *d;
        else if (tb.argU32(2)) item.descType = tb.mem_.read32(tb.argU32(2));
        tb.retI16(AEHelper::putItem(*l, tb.argI32(1), std::move(item)));
    });
    reg("AEGetNthDesc", [](PPCToolbox& tb) {
        PPCAppleEventDesc* l = AEHelper::find(tb, tb.argU32(0));
        int32_t idx = tb.argI32(1);
        uint32_t want = tb.argU32(2), kwOut = tb.argU32(3), res = tb.argU32(4);
        if (!l || idx < 1 || static_cast<size_t>(idx) > l->items.size() || !res) { tb.retI16(-1701); return; }
        PPCAppleEventDesc out;
        if (!AEHelper::coerce(l->items[static_cast<size_t>(idx - 1)], want, out)) { tb.retI16(-1700); return; }
        AEHelper::writeType(tb, kwOut, fourCC("----"));
        tb.allocAEDesc(out, res);
        tb.retI16(0);
    });
    reg("AEDeleteItem", [](PPCToolbox& tb) {
        PPCAppleEventDesc* l = AEHelper::find(tb, tb.argU32(0));
        int32_t idx = tb.argI32(1);
        if (!l || idx < 1 || static_cast<size_t>(idx) > l->items.size()) { tb.retI16(-1701); return; }
        l->items.erase(l->items.begin() + (idx - 1));
        tb.retI16(0);
    });
    // Coercion-aware parameter/item readers (replace the raw readers registered above)
    reg("AEGetParamPtr", [](PPCToolbox& tb) {
        PPCAppleEventDesc* ev = AEHelper::find(tb, tb.argU32(0));
        uint32_t kw = tb.argU32(1), want = tb.argU32(2);
        uint32_t typeOut = tb.argU32(3), dataOut = tb.argU32(4), maxSz = tb.argU32(5), actOut = tb.argU32(6);
        if (!ev) { tb.retI16(-1701); return; }
        auto pit = ev->params.find(kw);
        if (pit == ev->params.end()) { tb.retI16(-1701); return; } // errAEDescNotFound
        PPCAppleEventDesc out;
        if (!AEHelper::coerce(pit->second, want, out)) { tb.retI16(-1700); return; }
        AEHelper::writeType(tb, typeOut, out.descType);
        uint32_t n = std::min<uint32_t>(static_cast<uint32_t>(out.data.size()), maxSz);
        if (dataOut && n > 0u) tb.mem_.writeBytes(dataOut, out.data.data(), n);
        AEHelper::writeType(tb, actOut, static_cast<uint32_t>(out.data.size()));
        tb.retI16(0);
    });
    reg("AEGetParamDesc", [](PPCToolbox& tb) {
        PPCAppleEventDesc* ev = AEHelper::find(tb, tb.argU32(0));
        uint32_t kw = tb.argU32(1), want = tb.argU32(2), res = tb.argU32(3);
        if (!ev || !res) { tb.retI16(-1701); return; }
        auto pit = ev->params.find(kw);
        if (pit == ev->params.end()) { tb.retI16(-1701); return; }
        PPCAppleEventDesc out;
        if (!AEHelper::coerce(pit->second, want, out)) { tb.retI16(-1700); return; }
        tb.allocAEDesc(out, res);
        tb.retI16(0);
    });
    reg("AEGetNthPtr", [](PPCToolbox& tb) {
        PPCAppleEventDesc* l = AEHelper::find(tb, tb.argU32(0));
        int32_t idx = tb.argI32(1);
        uint32_t want = tb.argU32(2), kwOut = tb.argU32(3), tcOut = tb.argU32(4), dp = tb.argU32(5);
        uint32_t maxSz = tb.argU32(6), actOut = tb.argU32(7);
        if (!l || idx < 1 || static_cast<size_t>(idx) > l->items.size()) { tb.retI16(-1701); return; }
        PPCAppleEventDesc out;
        if (!AEHelper::coerce(l->items[static_cast<size_t>(idx - 1)], want, out)) { tb.retI16(-1700); return; }
        AEHelper::writeType(tb, kwOut, fourCC("----"));
        AEHelper::writeType(tb, tcOut, out.descType);
        uint32_t n = std::min<uint32_t>(static_cast<uint32_t>(out.data.size()), maxSz);
        if (dp && n > 0u) tb.mem_.writeBytes(dp, out.data.data(), n);
        AEHelper::writeType(tb, actOut, static_cast<uint32_t>(out.data.size()));
        tb.retI16(0);
    });
    reg("AEPutParamDesc", [](PPCToolbox& tb) {
        PPCAppleEventDesc* ev = AEHelper::find(tb, tb.argU32(0));
        PPCAppleEventDesc* d = AEHelper::find(tb, tb.argU32(2));
        if (!ev) { tb.retI16(-1704); return; }
        PPCAppleEventDesc item;
        if (d) item = *d;
        ev->params[tb.argU32(1)] = std::move(item);
        tb.retI16(0);
    });
    reg("AEDeleteParam", [](PPCToolbox& tb) {
        PPCAppleEventDesc* ev = AEHelper::find(tb, tb.argU32(0));
        if (!ev || ev->params.erase(tb.argU32(1)) == 0u) { tb.retI16(-1701); return; }
        tb.retI16(0);
    });
    // AERecord keyword accessors share the AppleEvent parameter implementation (as in AppleEvents.h)
    handlerTable_["AEPutKeyPtr"]     = handlerTable_["AEPutParamPtr"];
    handlerTable_["AEGetKeyPtr"]     = handlerTable_["AEGetParamPtr"];
    handlerTable_["AEPutKeyDesc"]    = handlerTable_["AEPutParamDesc"];
    handlerTable_["AEGetKeyDesc"]    = handlerTable_["AEGetParamDesc"];
    handlerTable_["AEDeleteKeyDesc"] = handlerTable_["AEDeleteParam"];
    reg("AECoerceDesc", [](PPCToolbox& tb) {
        PPCAppleEventDesc* d = AEHelper::find(tb, tb.argU32(0));
        uint32_t res = tb.argU32(2);
        if (!d || !res) { tb.retI16(-1704); return; }
        PPCAppleEventDesc out;
        if (!AEHelper::coerce(*d, tb.argU32(1), out)) { tb.retI16(-1700); return; }
        tb.allocAEDesc(out, res);
        tb.retI16(0);
    });
    reg("AECoercePtr", [](PPCToolbox& tb) {
        PPCAppleEventDesc in;
        in.descType = tb.argU32(0);
        in.data = AEHelper::readData(tb, tb.argU32(1), tb.argU32(2));
        uint32_t res = tb.argU32(4);
        PPCAppleEventDesc out;
        if (!res || !AEHelper::coerce(in, tb.argU32(3), out)) { tb.retI16(-1700); return; }
        tb.allocAEDesc(out, res);
        tb.retI16(0);
    });
    reg("AESend", [](PPCToolbox& tb) {
        // AESend(const AppleEvent* theAppleEvent, AppleEvent* reply, AESendMode sendMode, ...)
        uint32_t aePtr = tb.argU32(0), replyPtr = tb.argU32(1), sendMode = tb.argU32(2);
        PPCAppleEventDesc* ev = AEHelper::find(tb, aePtr);
        if (!ev) { tb.retI16(-1704); return; }
        auto typeOf = [&](uint32_t kw) -> uint32_t {
            auto it = ev->params.find(kw);
            if (it == ev->params.end() || it->second.data.size() < 4) return 0u;
            const auto& b = it->second.data;
            return (uint32_t(b[0]) << 24) | (uint32_t(b[1]) << 16) | (uint32_t(b[2]) << 8) | b[3];
        };
        uint64_t k = (static_cast<uint64_t>(typeOf(fourCC("evcl"))) << 32) | typeOf(fourCC("evid"));
        const bool wantReply = (sendMode & 3u) == 3u; // kAEWaitReply
        uint32_t repH = 0u;
        if (replyPtr) {
            if (wantReply) {
                PPCAppleEventDesc rep; rep.descType = fourCC("aevt");
                PPCAppleEventDesc ans; ans.descType = fourCC("type"); ans.data = {'a', 'e', 'v', 't'};
                rep.params[fourCC("evcl")] = ans;
                ans.data = {'a', 'n', 's', 'r'};
                rep.params[fourCC("evid")] = ans;
                repH = tb.allocAEDesc(rep, replyPtr);
            } else {
                tb.mem_.write32(replyPtr, fourCC("null"));
                tb.mem_.write32(replyPtr + 4u, 0u);
            }
        }
        auto hit = tb.aeHandlers_.find(k);
        uint32_t tvec = (hit != tb.aeHandlers_.end()) ? tb.resolveUPPToTVector(hit->second.first) : 0u;
        if (!tvec && hit != tb.aeHandlers_.end()) {
            // Tolerate a bare PowerPC TVector passed where a UPP is expected (common in CFM-only code)
            uint32_t cand = hit->second.first, code = cand ? tb.mem_.read32(cand) : 0u;
            if (cand && (cand & 3u) == 0u && code && (code & 3u) == 0u && code < RAM_SIZE + ROM_SIZE) tvec = cand;
        }
        if (!tvec) { tb.retI16(-1708); return; } // errAEEventNotHandled
        uint32_t cbArgs[3] = {aePtr, replyPtr, hit->second.second};
        int16_t err = static_cast<int16_t>(tb.cpu_.callTVector(tvec, cbArgs, 3u));
        if (err != 0 && repH) {
            auto rit = tb.aeDescs_.find(repH);
            if (rit != tb.aeDescs_.end()) {
                PPCAppleEventDesc e; e.descType = fourCC("shor");
                e.data = {static_cast<uint8_t>((static_cast<uint16_t>(err) >> 8) & 0xFF), static_cast<uint8_t>(err & 0xFF)};
                rit->second.params[fourCC("errn")] = e;
            }
        }
        tb.retI16(err);
    });

    // ---- Icon Utilities (IconSuites, PlotIconSuite/ID, Finder labels, mask hit-testing) ----
    struct IconHelper {
        static void initLabels(PPCToolbox& tb) {
            if (tb.finderLabelsInit_) return;
            tb.finderLabelsInit_ = true;
            const struct { uint16_t r, g, b; const char* n; } kDefaults[8] = {
                {0x0000, 0x0000, 0x0000, "None"},        {0xFFFF, 0x6666, 0x0000, "Essential"},
                {0xDDDD, 0x0000, 0x0000, "Hot"},         {0xFFFF, 0x0000, 0x9999, "In Progress"},
                {0x0000, 0x9999, 0xFFFF, "Cool"},        {0x0000, 0x0000, 0xDDDD, "Personal"},
                {0x0000, 0x7777, 0x0000, "Project 1"},   {0x6666, 0x3333, 0x0000, "Project 2"},
            };
            for (int i = 0; i < 8; ++i) tb.finderLabels_[static_cast<size_t>(i)] = {kDefaults[i].r, kDefaults[i].g, kDefaults[i].b, kDefaults[i].n};
        }
        struct Pick { uint32_t type = 0; uint32_t h = 0; int size = 32; int depth = 1; uint32_t maskH = 0; };
        // Choose the best icon for the destination rect & screen depth (8 > 4 > 1 bit; large vs small)
        static bool pick(PPCToolbox& tb, const PPCIconSuite& s, int rectSize, Pick& out) {
            auto has = [&](const char* t) { auto it = s.icons.find(fourCC(t)); return it != s.icons.end() && it->second ? it->second : 0u; };
            bool large = rectSize > 24 || (!has("ics#") && !has("ics8") && !has("ics4"));
            const char* t8 = large ? "icl8" : "ics8"; const char* t4 = large ? "icl4" : "ics4";
            const char* t1 = large ? "ICN#" : "ics#";
            out.size = large ? 32 : 16;
            out.maskH = has(t1);
            bool color = tb.qd_.colorMode() || tb.mem_.indexedColorMode();
            if (color && has(t8)) { out.type = fourCC(t8); out.h = has(t8); out.depth = 8; }
            else if (color && has(t4)) { out.type = fourCC(t4); out.h = has(t4); out.depth = 4; }
            else if (has(t1)) { out.type = fourCC(t1); out.h = has(t1); out.depth = 1; }
            else return false;
            return true;
        }
        static MacRect placeRect(const MacRect& r, int size, int16_t align) {
            int w = r.width(), h = r.height();
            int left = r.left + (w - size) / 2, top = r.top + (h - size) / 2; // kAlignAbsoluteCenter default
            int16_t horiz = static_cast<int16_t>(align & 0x0C), vert = static_cast<int16_t>(align & 0x03);
            if (horiz == 0x08) left = r.left;               // kAlignLeft
            else if (horiz == 0x0C) left = r.right - size;  // kAlignRight
            if (vert == 0x01) top = r.top;                  // kAlignTop
            else if (vert == 0x02) top = r.bottom - size;   // kAlignBottom
            return {static_cast<int16_t>(top), static_cast<int16_t>(left),
                    static_cast<int16_t>(top + size), static_cast<int16_t>(left + size)};
        }
        static bool maskBit(PPCToolbox& tb, uint32_t maskH, int size, int x, int y) {
            if (x < 0 || y < 0 || x >= size || y >= size) return false;
            uint32_t p = maskH ? tb.mem_.derefHandle(maskH) : 0u;
            int rb = size / 8;
            uint32_t need = static_cast<uint32_t>(rb * size * 2);
            if (!p || tb.mem_.getHandleSize(maskH) < need) return true; // no mask -> square icon
            uint8_t byte = tb.mem_.read8(p + static_cast<uint32_t>(rb * size + y * rb + x / 8));
            return (byte & (0x80u >> (x & 7))) != 0u;
        }
        static RGBColor pixelColor(PPCToolbox& tb, const Pick& pk, int x, int y) {
            uint32_t p = tb.mem_.derefHandle(pk.h);
            if (pk.depth == 8) {
                static MacRGB16 clut8[256]; static bool init = false; int cnt = 0;
                if (!init) { ColorQD::fillStandardMacCLUT(8, clut8, cnt); init = true; }
                const MacRGB16& c = clut8[tb.mem_.read8(p + static_cast<uint32_t>(y * pk.size + x))];
                return {static_cast<uint8_t>(c.r >> 8), static_cast<uint8_t>(c.g >> 8), static_cast<uint8_t>(c.b >> 8)};
            }
            if (pk.depth == 4) {
                static MacRGB16 clut4[256]; static bool init4 = false; int cnt = 0;
                if (!init4) { ColorQD::fillStandardMacCLUT(4, clut4, cnt); init4 = true; }
                uint8_t byte = tb.mem_.read8(p + static_cast<uint32_t>(y * (pk.size / 2) + x / 2));
                const MacRGB16& c = clut4[(x & 1) ? (byte & 0x0F) : (byte >> 4)];
                return {static_cast<uint8_t>(c.r >> 8), static_cast<uint8_t>(c.g >> 8), static_cast<uint8_t>(c.b >> 8)};
            }
            int rb = pk.size / 8;
            bool black = (tb.mem_.read8(p + static_cast<uint32_t>(y * rb + x / 8)) & (0x80u >> (x & 7))) != 0u;
            return black ? RGBColor{0, 0, 0} : RGBColor{255, 255, 255};
        }
        static int16_t plot(PPCToolbox& tb, const MacRect& r, int16_t align, int16_t transform, uint32_t suiteH) {
            auto it = tb.iconSuites_.find(suiteH);
            if (it == tb.iconSuites_.end()) return -2580; // invalidIconRefErr-ish (paramErr family)
            Pick pk;
            if (!pick(tb, it->second, std::min(r.width(), r.height()), pk)) return -2582; // noSuchIconErr
            initLabels(tb);
            MacRect dst = placeRect(r, pk.size, align);
            int label = (transform >> 8) & 0x0F;
            if (label == 0) label = it->second.label;
            const bool selected = (transform & 0x4000) != 0, disabled = (transform & 0x0F) == 1;
            const bool offline = (transform & 0x0F) == 2, open = (transform & 0x0F) == 3;
            if (tb.currentPort_) tb.cqd_.syncQuickDrawFromPort(tb.currentPort_);
            for (int y = 0; y < pk.size; ++y) {
                for (int x = 0; x < pk.size; ++x) {
                    if (!maskBit(tb, pk.maskH, pk.size, x, y)) continue;
                    if ((disabled || offline) && ((x ^ y) & 1)) continue; // 50% dither veil
                    RGBColor c = pixelColor(tb, pk, x, y);
                    if (open) c = ((x + y) & 1) ? RGBColor{0, 0, 0} : RGBColor{255, 255, 255};
                    if (label > 0 && label < 8 && pk.depth > 1) {
                        const auto& lc = tb.finderLabels_[static_cast<size_t>(label)];
                        auto mix = [](uint8_t a, uint16_t b) { return static_cast<uint8_t>((a * 2 + (b >> 8)) / 3); };
                        c = {mix(c.r, lc.r), mix(c.g, lc.g), mix(c.b, lc.b)};
                    }
                    if (selected) c = {static_cast<uint8_t>(c.r / 2), static_cast<uint8_t>(c.g / 2), static_cast<uint8_t>(c.b / 2)};
                    tb.qd_.setCPixelLocal(dst.left + x, dst.top + y, c, tb.qd_.nearestClutIndex(c));
                }
            }
            tb.mem_.markDisplayDirty();
            return 0;
        }
        static bool hit(PPCToolbox& tb, MacPoint pt, const MacRect& r, int16_t align, uint32_t suiteH) {
            auto it = tb.iconSuites_.find(suiteH);
            if (it == tb.iconSuites_.end()) return false;
            Pick pk;
            if (!pick(tb, it->second, std::min(r.width(), r.height()), pk)) return false;
            MacRect dst = placeRect(r, pk.size, align);
            return maskBit(tb, pk.maskH, pk.size, pt.h - dst.left, pt.v - dst.top);
        }
        static uint32_t loadSuite(PPCToolbox& tb, int16_t resID, uint32_t selector) {
            static const struct { const char* t; uint32_t bit; } kTypes[] = {
                {"ICN#", 0x00000001u}, {"icl4", 0x00000002u}, {"icl8", 0x00000004u},
                {"ics#", 0x00000100u}, {"ics4", 0x00000200u}, {"ics8", 0x00000400u},
            };
            PPCIconSuite s;
            for (const auto& t : kTypes) {
                if (!(selector & t.bit)) continue;
                uint32_t h = tb.vfs_.loadResourceHandle(tb.mem_, fourCC(t.t), resID, false, true);
                if (h) s.icons[fourCC(t.t)] = h;
            }
            if (s.icons.empty()) return 0u;
            uint32_t suiteH = tb.mem_.newHandle(8u, true);
            tb.iconSuites_[suiteH] = std::move(s);
            return suiteH;
        }
    };
    reg("NewIconSuite", [](PPCToolbox& tb) {
        uint32_t out = tb.argU32(0);
        uint32_t h = tb.mem_.newHandle(8u, true);
        if (!h || !out) { tb.retI16(-108); return; }
        tb.iconSuites_[h] = PPCIconSuite{};
        tb.mem_.write32(out, h);
        tb.retI16(0);
    });
    reg("AddIconToSuite", [](PPCToolbox& tb) {
        auto it = tb.iconSuites_.find(tb.argU32(1));
        if (it == tb.iconSuites_.end()) { tb.retI16(-50); return; }
        it->second.icons[tb.argU32(2)] = tb.argU32(0);
        tb.retI16(0);
    });
    reg("GetIconFromSuite", [](PPCToolbox& tb) {
        uint32_t out = tb.argU32(0);
        auto it = tb.iconSuites_.find(tb.argU32(1));
        if (out) tb.mem_.write32(out, 0u);
        if (it == tb.iconSuites_.end()) { tb.retI16(-50); return; }
        auto ic = it->second.icons.find(tb.argU32(2));
        if (ic == it->second.icons.end() || !ic->second) { tb.retI16(-2582); return; } // noSuchIconErr
        if (out) tb.mem_.write32(out, ic->second);
        tb.retI16(0);
    });
    reg("GetIconSuite", [](PPCToolbox& tb) {
        uint32_t out = tb.argU32(0);
        uint32_t h = IconHelper::loadSuite(tb, tb.argI16(1), tb.argU32(2));
        if (out) tb.mem_.write32(out, h);
        tb.retI16(h ? 0 : -192); // resNotFound
    });
    reg("DisposeIconSuite", [](PPCToolbox& tb) {
        uint32_t suiteH = tb.argU32(0);
        auto it = tb.iconSuites_.find(suiteH);
        if (it == tb.iconSuites_.end()) { tb.retI16(-50); return; }
        if (tb.argBool(1)) {
            for (auto& kv : it->second.icons) if (kv.second) tb.mem_.disposeHandle(kv.second);
        }
        tb.iconSuites_.erase(it);
        tb.mem_.disposeHandle(suiteH);
        tb.retI16(0);
    });
    reg("PlotIconSuite", [](PPCToolbox& tb) {
        tb.retI16(IconHelper::plot(tb, tb.mem_.readRect(tb.argU32(0)), tb.argI16(1), tb.argI16(2), tb.argU32(3)));
    });
    reg("PlotIconID", [](PPCToolbox& tb) {
        uint32_t suiteH = IconHelper::loadSuite(tb, tb.argI16(3), 0x00000707u);
        if (!suiteH) { tb.retI16(-192); return; }
        int16_t err = IconHelper::plot(tb, tb.mem_.readRect(tb.argU32(0)), tb.argI16(1), tb.argI16(2), suiteH);
        for (auto& kv : tb.iconSuites_[suiteH].icons) if (kv.second) tb.mem_.disposeHandle(kv.second);
        tb.iconSuites_.erase(suiteH);
        tb.mem_.disposeHandle(suiteH);
        tb.retI16(err);
    });
    reg("PlotCIconHandle", [](PPCToolbox& tb) {
        // PlotCIconHandle(const Rect*, IconAlignmentType, IconTransformType, CIconHandle)
        uint32_t ciH = tb.argU32(3);
        if (!ciH) { tb.retI16(-50); return; }
        tb.cqd_.plotCIcon(tb.currentPort_, tb.mem_.readRect(tb.argU32(0)), ciH);
        tb.retI16(0);
    });
    reg("SetSuiteLabel", [](PPCToolbox& tb) {
        auto it = tb.iconSuites_.find(tb.argU32(0));
        int16_t lbl = tb.argI16(1);
        if (it == tb.iconSuites_.end() || lbl < 0 || lbl > 7) { tb.retI16(-50); return; }
        it->second.label = lbl;
        tb.retI16(0);
    });
    reg("GetSuiteLabel", [](PPCToolbox& tb) {
        auto it = tb.iconSuites_.find(tb.argU32(0));
        tb.retI16(it != tb.iconSuites_.end() ? it->second.label : 0);
    });
    reg("GetLabel", [](PPCToolbox& tb) {
        int16_t n = tb.argI16(0);
        if (n < 0 || n > 7) { tb.retI16(-50); return; }
        IconHelper::initLabels(tb);
        const auto& l = tb.finderLabels_[static_cast<size_t>(n)];
        if (uint32_t c = tb.argU32(1)) { tb.mem_.write16(c, l.r); tb.mem_.write16(c + 2u, l.g); tb.mem_.write16(c + 4u, l.b); }
        if (uint32_t s = tb.argU32(2)) tb.mem_.writePString(s, l.name, 255);
        tb.retI16(0);
    });
    reg("SetLabel", [](PPCToolbox& tb) {
        int16_t n = tb.argI16(0);
        if (n < 1 || n > 7) { tb.retI16(-50); return; } // label 0 ("None") is fixed
        IconHelper::initLabels(tb);
        auto& l = tb.finderLabels_[static_cast<size_t>(n)];
        if (uint32_t c = tb.argU32(1)) { l.r = tb.mem_.read16(c); l.g = tb.mem_.read16(c + 2u); l.b = tb.mem_.read16(c + 4u); }
        if (uint32_t s = tb.argU32(2)) l.name = tb.mem_.readPString(s);
        tb.retI16(0);
    });
    reg("PtInIconSuite", [](PPCToolbox& tb) {
        tb.retBool(IconHelper::hit(tb, unpackPoint(tb.argU32(0)), tb.mem_.readRect(tb.argU32(1)), tb.argI16(2), tb.argU32(3)));
    });
    reg("PtInIconID", [](PPCToolbox& tb) {
        uint32_t suiteH = IconHelper::loadSuite(tb, tb.argI16(3), 0x00000707u);
        bool r = suiteH && IconHelper::hit(tb, unpackPoint(tb.argU32(0)), tb.mem_.readRect(tb.argU32(1)), tb.argI16(2), suiteH);
        if (suiteH) {
            for (auto& kv : tb.iconSuites_[suiteH].icons) if (kv.second) tb.mem_.disposeHandle(kv.second);
            tb.iconSuites_.erase(suiteH);
            tb.mem_.disposeHandle(suiteH);
        }
        tb.retBool(r);
    });

    // ---- Picture Utilities (GetPictInfo / GetPixMapInfo / NewPictInfo / Record* / Retrieve / Dispose) ----
    struct PUHelper {
        enum : int16_t { kVersionErr = -11000, kIDErr = -11001, kColorsErr = -11004, kDataErr = -11005 };
        static void addHistogramFromPort32(PPCToolbox& tb, uint32_t pixels, int w, int h, PPCPictInfoAccum& acc) {
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    ++acc.hist[tb.mem_.read32(pixels + static_cast<uint32_t>((y * w + x) * 4)) & 0x00FFFFFFu];
        }
        static void unionBounds(PPCPictInfoAccum& acc, const MacRect& r) {
            if (!acc.hasBounds) { acc.bounds = r; acc.hasBounds = true; return; }
            acc.bounds.top = std::min(acc.bounds.top, r.top); acc.bounds.left = std::min(acc.bounds.left, r.left);
            acc.bounds.bottom = std::max(acc.bounds.bottom, r.bottom); acc.bounds.right = std::max(acc.bounds.right, r.right);
        }
        static bool addPict(PPCToolbox& tb, uint32_t picH, PPCPictInfoAccum& acc) {
            if (!picH || !tb.mem_.derefHandle(picH) || tb.mem_.getHandleSize(picH) < 12u) return false;
            MacRect frame = tb.mem_.readRect(tb.mem_.derefHandle(picH) + 2u);
            int w = std::clamp(frame.width(), 1, 1024), h = std::clamp(frame.height(), 1, 1024);
            if (frame.empty()) return false;
            // Render into a private 32-bit offscreen CGrafPort to census unique colors exactly
            uint32_t pixels = tb.mem_.newPtr(static_cast<uint32_t>(w * h * 4), true);
            uint32_t pmH = tb.cqd_.newPixMap();
            uint32_t port = tb.mem_.newPtr(108u, true);
            if (!pixels || !pmH || !port) return false;
            uint32_t pm = tb.mem_.derefHandle(pmH);
            MacRect lb = {0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)};
            tb.mem_.write32(pm + 0u, pixels);
            tb.mem_.write16(pm + 4u, static_cast<uint16_t>(0x8000u | ((w * 4) & 0x3FFF)));
            tb.mem_.writeRect(pm + 6u, lb);
            tb.mem_.write16(pm + 30u, 16u); tb.mem_.write16(pm + 32u, 32u);
            tb.mem_.write16(pm + 34u, 3u);  tb.mem_.write16(pm + 36u, 8u);
            tb.mem_.write32(pm + 42u, 0u);
            for (int i = 0; i < w * h; ++i) tb.mem_.write32(pixels + static_cast<uint32_t>(i * 4), 0x00FFFFFFu);
            tb.cqd_.initCGrafPort(port, lb, lb, pmH);
            PictStats st;
            bool ok = PictDecoder::drawPicture(tb.mem_, tb.qd_, tb.cqd_, port, picH, lb, &st);
            if (ok) {
                addHistogramFromPort32(tb, pixels, w, h, acc);
                acc.textCount += st.textCount; acc.lineCount += st.lineCount; acc.rectCount += st.rectCount;
                acc.rRectCount += st.rRectCount; acc.ovalCount += st.ovalCount; acc.arcCount += st.arcCount;
                acc.polyCount += st.polyCount; acc.regionCount += st.regionCount; acc.bitMapCount += st.bitMapCount;
                acc.pixMapCount += st.pixMapCount; acc.commentCount += st.commentCount;
                acc.commentKinds.insert(st.commentKinds.begin(), st.commentKinds.end());
                acc.fontIds.insert(st.fontIds.begin(), st.fontIds.end());
                acc.depth = std::max(acc.depth, st.maxDepth);
                acc.hRes = st.hRes; acc.vRes = st.vRes;
                unionBounds(acc, frame);
            }
            tb.cqd_.closeCGrafPort(port);
            tb.cqd_.disposePixMap(pmH);
            tb.mem_.disposePtr(port);
            tb.mem_.disposePtr(pixels);
            if (tb.currentPort_) tb.cqd_.syncQuickDrawFromPort(tb.currentPort_);
            return ok;
        }
        static bool addPixMap(PPCToolbox& tb, uint32_t pmH, PPCPictInfoAccum& acc) {
            uint32_t pm = pmH ? tb.mem_.derefHandle(pmH) : 0u;
            if (!pm) return false;
            uint32_t base = tb.mem_.read32(pm);
            int rb = tb.mem_.read16(pm + 4u) & 0x3FFF;
            MacRect b = tb.mem_.readRect(pm + 6u);
            int depth = tb.mem_.read16(pm + 32u);
            if (!base || b.empty() || rb <= 0) return false;
            MacRGB16 clut[256]; int clutCount = 0;
            uint32_t ct = tb.mem_.read32(pm + 42u) ? tb.mem_.derefHandle(tb.mem_.read32(pm + 42u)) : 0u;
            if (depth <= 8) {
                if (ct) {
                    clutCount = std::min<int>(256, tb.mem_.read16(ct + 6u) + 1);
                    for (int i = 0; i < clutCount; ++i) {
                        uint32_t e = ct + 8u + static_cast<uint32_t>(i * 8);
                        clut[i] = {tb.mem_.read16(e + 2u), tb.mem_.read16(e + 4u), tb.mem_.read16(e + 6u)};
                    }
                } else {
                    ColorQD::fillStandardMacCLUT(std::max(1, depth), clut, clutCount);
                }
            }
            for (int y = 0; y < b.height(); ++y) {
                uint32_t row = base + static_cast<uint32_t>(y * rb);
                for (int x = 0; x < b.width(); ++x) {
                    uint32_t rgb = 0;
                    if (depth == 32) rgb = tb.mem_.read32(row + static_cast<uint32_t>(x * 4)) & 0x00FFFFFFu;
                    else if (depth == 16) {
                        uint16_t v = tb.mem_.read16(row + static_cast<uint32_t>(x * 2));
                        auto e5 = [](uint32_t c) { return (c << 3) | (c >> 2); };
                        rgb = (e5((v >> 10) & 31u) << 16) | (e5((v >> 5) & 31u) << 8) | e5(v & 31u);
                    } else if (depth >= 1 && depth <= 8) {
                        int bitPos = x * depth;
                        uint8_t byte = tb.mem_.read8(row + static_cast<uint32_t>(bitPos / 8));
                        int idx = (byte >> (8 - depth - (bitPos % 8))) & ((1 << depth) - 1);
                        const MacRGB16& c = clut[std::min(idx, std::max(0, clutCount - 1))];
                        rgb = (uint32_t(c.r >> 8) << 16) | (uint32_t(c.g >> 8) << 8) | uint32_t(c.b >> 8);
                    }
                    ++acc.hist[rgb];
                }
            }
            ++acc.pixMapCount;
            acc.depth = std::max<int16_t>(acc.depth, static_cast<int16_t>(depth));
            acc.hRes = tb.mem_.read32(pm + 22u); acc.vRes = tb.mem_.read32(pm + 26u);
            unionBounds(acc, b);
            return true;
        }
        static int16_t fill(PPCToolbox& tb, const PPCPictInfoAccum& acc, uint32_t info, int16_t verb, int16_t colorsRequested) {
            if (!info) return -50;
            if (colorsRequested < 0 || colorsRequested > 256) return kColorsErr;
            tb.mem_.zeroBytes(info, 104u);
            const bool suppressBW = (verb & 16) != 0;
            std::vector<std::pair<uint32_t, uint32_t>> colors(acc.hist.begin(), acc.hist.end());
            if (suppressBW) {
                colors.erase(std::remove_if(colors.begin(), colors.end(), [](const std::pair<uint32_t, uint32_t>& c) {
                    return c.first == 0x000000u || c.first == 0xFFFFFFu; }), colors.end());
            }
            std::sort(colors.begin(), colors.end(), [](const auto& a, const auto& b) {
                return a.second != b.second ? a.second > b.second : a.first < b.first; // popularity pick method
            });
            tb.mem_.write16(info + 0u, 0u);                                        // version
            tb.mem_.write32(info + 2u, static_cast<uint32_t>(colors.size()));     // uniqueColors
            size_t n = std::min<size_t>(colors.size(), static_cast<size_t>(colorsRequested));
            if ((verb & 1) && n > 0) {                                             // returnColorTable
                uint32_t h = tb.mem_.newHandle(static_cast<uint32_t>(8 + 8 * n), true);
                uint32_t p = tb.mem_.derefHandle(h);
                tb.mem_.write32(p, 0x504E4654u); tb.mem_.write16(p + 4u, 0u);
                tb.mem_.write16(p + 6u, static_cast<uint16_t>(n - 1));
                for (size_t i = 0; i < n; ++i) {
                    uint32_t e = p + 8u + static_cast<uint32_t>(i * 8), c = colors[i].first;
                    tb.mem_.write16(e, static_cast<uint16_t>(i));
                    tb.mem_.write16(e + 2u, static_cast<uint16_t>(((c >> 16) & 0xFFu) * 257u));
                    tb.mem_.write16(e + 4u, static_cast<uint16_t>(((c >> 8) & 0xFFu) * 257u));
                    tb.mem_.write16(e + 6u, static_cast<uint16_t>((c & 0xFFu) * 257u));
                }
                tb.mem_.write32(info + 10u, h);
            }
            if ((verb & 2) && n > 0) {                                             // returnPalette
                uint32_t h = tb.mem_.newHandle(static_cast<uint32_t>(16 + 16 * n), true);
                uint32_t p = tb.mem_.derefHandle(h);
                tb.mem_.write16(p, static_cast<uint16_t>(n));
                for (size_t i = 0; i < n; ++i) {
                    uint32_t e = p + 16u + static_cast<uint32_t>(i * 16), c = colors[i].first;
                    tb.mem_.write16(e, static_cast<uint16_t>(((c >> 16) & 0xFFu) * 257u));
                    tb.mem_.write16(e + 2u, static_cast<uint16_t>(((c >> 8) & 0xFFu) * 257u));
                    tb.mem_.write16(e + 4u, static_cast<uint16_t>((c & 0xFFu) * 257u));
                    tb.mem_.write16(e + 6u, 0x0002u); // pmTolerant
                }
                tb.mem_.write32(info + 6u, h);
            }
            tb.mem_.write32(info + 14u, acc.hRes);
            tb.mem_.write32(info + 18u, acc.vRes);
            tb.mem_.write16(info + 22u, static_cast<uint16_t>(acc.depth));
            tb.mem_.writeRect(info + 24u, acc.bounds);
            const uint32_t counts[11] = {acc.textCount, acc.lineCount, acc.rectCount, acc.rRectCount, acc.ovalCount,
                                         acc.arcCount, acc.polyCount, acc.regionCount, acc.bitMapCount,
                                         acc.pixMapCount, acc.commentCount};
            for (int i = 0; i < 11; ++i) tb.mem_.write32(info + 32u + static_cast<uint32_t>(i * 4), counts[i]);
            tb.mem_.write32(info + 76u, (verb & 4) ? static_cast<uint32_t>(acc.commentKinds.size()) : 0u);
            tb.mem_.write32(info + 84u, (verb & 8) ? static_cast<uint32_t>(acc.fontIds.size()) : 0u);
            return 0;
        }
    };
    reg("GetPictInfo", [](PPCToolbox& tb) {
        PPCPictInfoAccum acc;
        if (tb.argI16(5) != 0) { tb.retI16(PUHelper::kVersionErr); return; }
        if (!PUHelper::addPict(tb, tb.argU32(0), acc)) { tb.retI16(PUHelper::kDataErr); return; }
        tb.retI16(PUHelper::fill(tb, acc, tb.argU32(1), tb.argI16(2), tb.argI16(3)));
    });
    reg("GetPixMapInfo", [](PPCToolbox& tb) {
        PPCPictInfoAccum acc;
        if (tb.argI16(5) != 0) { tb.retI16(PUHelper::kVersionErr); return; }
        if (!PUHelper::addPixMap(tb, tb.argU32(0), acc)) { tb.retI16(PUHelper::kDataErr); return; }
        tb.retI16(PUHelper::fill(tb, acc, tb.argU32(1), tb.argI16(2), tb.argI16(3)));
    });
    reg("NewPictInfo", [](PPCToolbox& tb) {
        uint32_t out = tb.argU32(0);
        if (!out) { tb.retI16(-50); return; }
        if (tb.argI16(4) != 0) { tb.retI16(PUHelper::kVersionErr); return; }
        int16_t colors = tb.argI16(2);
        if (colors < 0 || colors > 256) { tb.retI16(PUHelper::kColorsErr); return; }
        PPCPictInfoAccum acc;
        acc.verb = tb.argI16(1); acc.colorsRequested = colors;
        acc.colorPickMethod = tb.argI16(3); acc.version = tb.argI16(4);
        uint32_t id = tb.nextPictInfoID_++;
        tb.pictInfos_[id] = std::move(acc);
        tb.mem_.write32(out, id);
        tb.retI16(0);
    });
    reg("RecordPictInfo", [](PPCToolbox& tb) {
        auto it = tb.pictInfos_.find(tb.argU32(0));
        if (it == tb.pictInfos_.end()) { tb.retI16(PUHelper::kIDErr); return; }
        tb.retI16(PUHelper::addPict(tb, tb.argU32(1), it->second) ? 0 : PUHelper::kDataErr);
    });
    reg("RecordPixMapInfo", [](PPCToolbox& tb) {
        auto it = tb.pictInfos_.find(tb.argU32(0));
        if (it == tb.pictInfos_.end()) { tb.retI16(PUHelper::kIDErr); return; }
        tb.retI16(PUHelper::addPixMap(tb, tb.argU32(1), it->second) ? 0 : PUHelper::kDataErr);
    });
    reg("RetrievePictInfo", [](PPCToolbox& tb) {
        auto it = tb.pictInfos_.find(tb.argU32(0));
        if (it == tb.pictInfos_.end()) { tb.retI16(PUHelper::kIDErr); return; }
        tb.retI16(PUHelper::fill(tb, it->second, tb.argU32(1), it->second.verb, tb.argI16(2)));
    });
    reg("DisposPictInfo", [](PPCToolbox& tb) {
        tb.retI16(tb.pictInfos_.erase(tb.argU32(0)) ? 0 : PUHelper::kIDErr);
    });
    handlerTable_["DisposePictInfo"] = handlerTable_["DisposPictInfo"];
    // ---- DrawSprocketLib (Full Offscreen Back-Buffer Management & Smooth Gamma Fading) ----
    struct DSpHelper {
        static void ensureFrontBuffer(PPCToolbox& tb) {
            if (!tb.screenPort_ || !tb.cqd_.mainClut()) {
                tb.initDataExports();
            }
        }
        static DSpContextObj* findCtx(PPCToolbox& tb, uint32_t ref) {
            auto it = tb.dspContexts_.find(ref & 0x00FFFFFFu);
            return (it != tb.dspContexts_.end()) ? &it->second : nullptr;
        }
        static uint32_t pickValidDepth(uint32_t req, uint32_t fallback) {
            if (req == 8u || req == 16u || req == 32u) return req;
            if (req == 1u || req == 4u) return 8u;
            return fallback;
        }
        static void allocBackBuffer(PPCToolbox& tb, DSpContextObj& ctx) {
            if (ctx.backPortPtr != 0u) return;
            uint32_t w = std::clamp<uint32_t>(ctx.width, 64u, 2560u);
            uint32_t h = std::clamp<uint32_t>(ctx.height, 64u, 1600u);
            uint32_t depth = pickValidDepth(ctx.backDepth, 8u);
            uint32_t bpp = depth / 8u;
            uint32_t rb = ((w * bpp) + 3u) & ~3u;
            uint32_t pixBytes = rb * h;
            uint32_t pixels = tb.mem_.newPtr(pixBytes, true);
            uint32_t portPtr = tb.mem_.newPtr(156u, true);
            uint32_t pmH = tb.cqd_.newPixMap();
            if (!pixels || !portPtr || !pmH) {
                if (pixels) tb.mem_.disposePtr(pixels);
                if (portPtr) tb.mem_.disposePtr(portPtr);
                if (pmH) tb.cqd_.disposePixMap(pmH);
                return;
            }
            MacRect bounds{0, 0, static_cast<int16_t>(h), static_cast<int16_t>(w)};
            uint32_t pm = tb.mem_.derefHandle(pmH);
            if (pm) {
                tb.mem_.write32(pm + 0, pixels);
                tb.mem_.write16(pm + 4, static_cast<uint16_t>(0x8000u | (rb & 0x3FFFu)));
                tb.mem_.writeRect(pm + 6, bounds);
                tb.mem_.write16(pm + 14, 0u); // pmVersion
                tb.mem_.write16(pm + 16, 0u); // packType
                tb.mem_.write32(pm + 18, 0u); // packSize
                tb.mem_.write32(pm + 22, 0x00480000u);
                tb.mem_.write32(pm + 26, 0x00480000u);
                tb.mem_.write16(pm + 30, static_cast<uint16_t>(depth >= 16u ? 16u : 0u)); // RGBDirect vs Chunky
                tb.mem_.write16(pm + 32, static_cast<uint16_t>(depth));
                tb.mem_.write16(pm + 34, static_cast<uint16_t>(depth >= 16u ? 3u : 1u));
                tb.mem_.write16(pm + 36, static_cast<uint16_t>(depth == 32u ? 8u : (depth == 16u ? 5u : 8u)));
                tb.mem_.write32(pm + 42, depth >= 16u ? 0u : tb.cqd_.mainClut());
            }
            tb.cqd_.initCGrafPort(portPtr, bounds, bounds, pmH);
            ctx.backPortPtr  = portPtr;
            ctx.backPixMapH  = pmH;
            ctx.backPixels   = pixels;
            ctx.backRowBytes = rb;
            tb.dspBackBufGWorld_ = portPtr;
        }
        static void freeBackBuffer(PPCToolbox& tb, DSpContextObj& ctx) {
            uint32_t oldPort = ctx.backPortPtr;
            if (ctx.backPortPtr) {
                tb.cqd_.closeCGrafPort(ctx.backPortPtr);
                tb.mem_.disposePtr(ctx.backPortPtr);
                ctx.backPortPtr = 0;
            }
            if (ctx.backPixMapH) {
                tb.cqd_.disposePixMap(ctx.backPixMapH);
                ctx.backPixMapH = 0;
            }
            if (ctx.backPixels) {
                tb.mem_.disposePtr(ctx.backPixels);
                ctx.backPixels = 0;
            }
            ctx.backRowBytes = 0;
            if (oldPort != 0 && tb.dspBackBufGWorld_ == oldPort) tb.dspBackBufGWorld_ = 0;
        }
        static void applyGamma(PPCToolbox& tb, DSpContextObj& ctx, int32_t pct, uint32_t zeroColorPtr) {
            pct = std::clamp<int32_t>(pct, 0, 200);
            uint32_t mainClutH = tb.cqd_.mainClut();
            if (!mainClutH) { ctx.gammaPercent = pct; return; }
            if (!ctx.hasSavedClut) {
                int cnt = 0;
                if (tb.cqd_.readColorTable(mainClutH, ctx.savedClut.data(), cnt) && cnt > 0) {
                    ctx.hasSavedClut = true;
                } else {
                    ColorQD::fillStandardMacCLUT(8, ctx.savedClut.data(), cnt);
                    ctx.hasSavedClut = true;
                }
            }
            MacRGB16 zeroC{0, 0, 0};
            if (zeroColorPtr) {
                zeroC.r = tb.mem_.read16(zeroColorPtr + 0);
                zeroC.g = tb.mem_.read16(zeroColorPtr + 2);
                zeroC.b = tb.mem_.read16(zeroColorPtr + 4);
            }
            uint32_t ctPtr = tb.mem_.derefHandle(mainClutH);
            if (ctPtr) {
                int16_t ctSize = static_cast<int16_t>(tb.mem_.read16(ctPtr + 6));
                int count = std::min<int>(256, std::max<int>(0, ctSize + 1));
                for (int i = 0; i < count; ++i) {
                    uint32_t spec = ctPtr + 8u + static_cast<uint32_t>(i) * 8u;
                    uint16_t idx = tb.mem_.read16(spec + 0);
                    int srcI = (idx < 256u) ? static_cast<int>(idx) : i;
                    const MacRGB16& orig = ctx.savedClut[static_cast<size_t>(srcI)];
                    auto interp = [&](uint16_t o, uint16_t z) -> uint16_t {
                        if (pct <= 100) {
                            int32_t v = static_cast<int32_t>(z) +
                                        ((static_cast<int32_t>(o) - static_cast<int32_t>(z)) * pct) / 100;
                            return static_cast<uint16_t>(std::clamp<int32_t>(v, 0, 65535));
                        }
                        int32_t over = pct - 100;
                        int32_t v = static_cast<int32_t>(o) + ((65535 - static_cast<int32_t>(o)) * over) / 100;
                        return static_cast<uint16_t>(std::clamp<int32_t>(v, 0, 65535));
                    };
                    tb.mem_.write16(spec + 2, interp(orig.r, zeroC.r));
                    tb.mem_.write16(spec + 4, interp(orig.g, zeroC.g));
                    tb.mem_.write16(spec + 6, interp(orig.b, zeroC.b));
                }
                tb.mem_.write32(ctPtr + 0, tb.cqd_.nextCTSeed());
                tb.cqd_.syncClutToMemory(true);
                tb.mem_.markVramDirty();
            }
            ctx.gammaPercent = pct;
        }
    };

    reg("DSpStartup",  [](PPCToolbox& tb) { DSpHelper::ensureFrontBuffer(tb); tb.dspStarted_ = true; tb.retI32(0); });
    reg("DSpShutdown", [](PPCToolbox& tb) {
        for (auto& kv : tb.dspContexts_) {
            if (kv.second.hasSavedClut && kv.second.gammaPercent != 100) {
                DSpHelper::applyGamma(tb, kv.second, 100, 0u);
            }
            DSpHelper::freeBackBuffer(tb, kv.second);
        }
        tb.dspContexts_.clear();
        tb.dspContextPtr_ = 0;
        tb.dspBackBufGWorld_ = 0;
        tb.dspState_ = 2;
        tb.dspStarted_ = false;
        tb.retI32(0);
    });
    reg("DSpFindBestContext", [](PPCToolbox& tb) {
        uint32_t reqPtr = tb.argU32(0);
        uint32_t outCtx = tb.argU32(1);
        uint32_t ref = tb.mem_.newPtr(72u, true);
        if (!ref) { tb.retI32(-108); return; }
        DSpContextObj ctx;
        ctx.ref = ref;
        uint32_t scrW = tb.mem_.screenWidth();
        uint32_t scrH = tb.mem_.screenHeight();
        ctx.width        = scrW;
        ctx.height       = scrH;
        ctx.backDepth    = 8u;
        ctx.displayDepth = 8u;
        ctx.pageCount    = 2u;
        ctx.state        = 2u; // kDSpContextState_Inactive
        if (reqPtr) {
            uint32_t rw = tb.mem_.read32(reqPtr + 4u);
            uint32_t rh = tb.mem_.read32(reqPtr + 8u);
            uint32_t bbd = tb.mem_.read32(reqPtr + 40u);
            uint32_t dbd = tb.mem_.read32(reqPtr + 44u);
            uint32_t pc  = tb.mem_.read32(reqPtr + 48u);
            if (rw >= 64u && rw <= 2560u) ctx.width = rw;
            if (rh >= 64u && rh <= 1600u) ctx.height = rh;
            if (dbd == 8u || dbd == 16u || dbd == 32u) ctx.displayDepth = dbd;
            ctx.backDepth = DSpHelper::pickValidDepth(bbd, ctx.displayDepth);
            if (pc >= 1u && pc <= 3u) ctx.pageCount = pc;
        }
        tb.dspContexts_[ref] = ctx;
        tb.dspContextPtr_ = ref;
        if (outCtx) tb.mem_.write32(outCtx, ref);
        tb.retI32(0);
    });
    reg("DSpContext_GetAttributes", [](PPCToolbox& tb) {
        DSpContextObj* ctx = DSpHelper::findCtx(tb, tb.argU32(0));
        uint32_t outAttr = tb.argU32(1);
        if (!ctx || !outAttr) { tb.retI32(-30444); return; } // kDSpContextNotFoundErr
        tb.mem_.zeroBytes(outAttr, 72u);
        tb.mem_.write32(outAttr + 0u,  60u << 16); // 60 Hz Fixed
        tb.mem_.write32(outAttr + 4u,  ctx->width);
        tb.mem_.write32(outAttr + 8u,  ctx->height);
        tb.mem_.write32(outAttr + 20u, 2u); // kDSpColorNeeds_Request
        tb.mem_.write32(outAttr + 24u, tb.cqd_.mainClut());
        tb.mem_.write32(outAttr + 32u, ctx->backDepth);
        tb.mem_.write32(outAttr + 36u, ctx->displayDepth);
        tb.mem_.write32(outAttr + 40u, ctx->backDepth);
        tb.mem_.write32(outAttr + 44u, ctx->displayDepth);
        tb.mem_.write32(outAttr + 48u, ctx->pageCount);
        tb.retI32(0);
    });
    reg("DSpContext_Reserve", [](PPCToolbox& tb) {
        DSpContextObj* ctx = DSpHelper::findCtx(tb, tb.argU32(0));
        if (!ctx) { tb.retI32(-30444); return; }
        uint32_t reqPtr = tb.argU32(1);
        if (reqPtr) {
            uint32_t rw = tb.mem_.read32(reqPtr + 4u);
            uint32_t rh = tb.mem_.read32(reqPtr + 8u);
            uint32_t bbd = tb.mem_.read32(reqPtr + 40u);
            uint32_t dbd = tb.mem_.read32(reqPtr + 44u);
            if (rw >= 64u && rw <= 2560u) ctx->width = rw;
            if (rh >= 64u && rh <= 1600u) ctx->height = rh;
            if (dbd == 8u || dbd == 16u || dbd == 32u) ctx->displayDepth = dbd;
            if (bbd == 8u || bbd == 16u || bbd == 32u) ctx->backDepth = bbd;
        }
        ctx->reserved = true;
        DSpHelper::allocBackBuffer(tb, *ctx);
        tb.retI32(0);
    });
    reg("DSpContext_Release", [](PPCToolbox& tb) {
        DSpContextObj* ctx = DSpHelper::findCtx(tb, tb.argU32(0));
        if (!ctx) { tb.retI32(-30444); return; }
        if (ctx->hasSavedClut && ctx->gammaPercent != 100) {
            DSpHelper::applyGamma(tb, *ctx, 100, 0u);
            ctx->hasSavedClut = false;
        }
        DSpHelper::freeBackBuffer(tb, *ctx);
        ctx->reserved = false;
        ctx->state = 2u;
        tb.dspState_ = 2u;
        tb.retI32(0);
    });
    reg("DSpContext_SetState", [](PPCToolbox& tb) {
        uint32_t st = tb.argU32(1);
        if (DSpContextObj* ctx = DSpHelper::findCtx(tb, tb.argU32(0))) {
            ctx->state = st;
            if (st == 0u && !ctx->backPortPtr) DSpHelper::allocBackBuffer(tb, *ctx);
        }
        tb.dspState_ = st;
        tb.retI32(0);
    });
    reg("DSpContext_GetState", [](PPCToolbox& tb) {
        uint32_t st = tb.dspState_;
        if (DSpContextObj* ctx = DSpHelper::findCtx(tb, tb.argU32(0))) st = ctx->state;
        if (tb.argU32(1)) tb.mem_.write32(tb.argU32(1), st);
        tb.retI32(0);
    });
    reg("DSpContext_GetFrontBuffer", [](PPCToolbox& tb) {
        DSpHelper::ensureFrontBuffer(tb);
        if (tb.argU32(1)) tb.mem_.write32(tb.argU32(1), tb.screenPort_);
        tb.retI32(0);
    });
    reg("DSpContext_GetBackBuffer", [](PPCToolbox& tb) {
        uint32_t outPtr = tb.argU32(2);
        uint32_t port = tb.screenPort_;
        if (DSpContextObj* ctx = DSpHelper::findCtx(tb, tb.argU32(0))) {
            if (!ctx->backPortPtr) DSpHelper::allocBackBuffer(tb, *ctx);
            if (ctx->backPortPtr) port = ctx->backPortPtr;
        }
        if (outPtr) tb.mem_.write32(outPtr, port);
        tb.retI32(0);
    });
    reg("DSpContext_SwapBuffers", [](PPCToolbox& tb) {
        if (DSpContextObj* ctx = DSpHelper::findCtx(tb, tb.argU32(0))) {
            if (ctx->backPortPtr && tb.screenPort_) {
                MacRect srcR{0, 0, static_cast<int16_t>(ctx->height), static_cast<int16_t>(ctx->width)};
                int16_t dstW = static_cast<int16_t>(std::min<uint32_t>(ctx->width, tb.mem_.screenWidth()));
                int16_t dstH = static_cast<int16_t>(std::min<uint32_t>(ctx->height, tb.mem_.screenHeight()));
                MacRect dstR{0, 0, dstH, dstW};
                int16_t mode = (ctx->backDepth >= 16u) ? static_cast<int16_t>(srcCopy | ditherCopy) : static_cast<int16_t>(srcCopy);
                tb.cqd_.copyBits(tb.screenPort_, ctx->backPortPtr + 2u, tb.screenPort_ + 2u,
                                 srcR, dstR, mode, 0u);
            }
        }
        tb.mem_.markVramDirty();
        tb.retI32(0);
    });
    reg("DSpContext_FadeGamma", [](PPCToolbox& tb) {
        DSpContextObj* ctx = DSpHelper::findCtx(tb, tb.argU32(0));
        if (!ctx) { tb.retI32(-30444); return; }
        DSpHelper::applyGamma(tb, *ctx, tb.argI32(1), tb.argU32(2));
        tb.retI32(0);
    });
    reg("DSpContext_FadeGammaOut", [](PPCToolbox& tb) {
        DSpContextObj* ctx = DSpHelper::findCtx(tb, tb.argU32(0));
        if (!ctx) { tb.retI32(-30444); return; }
        DSpHelper::applyGamma(tb, *ctx, 0, tb.argU32(1));
        tb.retI32(0);
    });
    reg("DSpContext_FadeGammaIn", [](PPCToolbox& tb) {
        DSpContextObj* ctx = DSpHelper::findCtx(tb, tb.argU32(0));
        if (!ctx) { tb.retI32(-30444); return; }
        DSpHelper::applyGamma(tb, *ctx, 100, tb.argU32(1));
        ctx->hasSavedClut = false;
        tb.retI32(0);
    });
    reg("DSpContext_GetCLUTEntries", [](PPCToolbox& tb) {
        uint32_t outEntries = tb.argU32(1);
        uint16_t start = tb.argU16(2);
        uint16_t last  = tb.argU16(3);
        if (outEntries && start <= last && last < 256u) {
            MacRGB16 clut[256]; int cnt = 0;
            if (tb.cqd_.readColorTable(tb.cqd_.mainClut(), clut, cnt)) {
                for (uint16_t i = start; i <= last; ++i) {
                    uint32_t dst = outEntries + static_cast<uint32_t>(i - start) * 8u;
                    tb.mem_.write16(dst + 0, i);
                    tb.mem_.write16(dst + 2, clut[i].r);
                    tb.mem_.write16(dst + 4, clut[i].g);
                    tb.mem_.write16(dst + 6, clut[i].b);
                }
            }
        }
        tb.retI32(0);
    });
    reg("DSpContext_SetCLUTEntries", [](PPCToolbox& tb) {
        uint32_t inEntries = tb.argU32(1);
        uint16_t start = tb.argU16(2);
        uint16_t last  = tb.argU16(3);
        if (inEntries && start <= last && last < 256u) {
            tb.cqd_.setEntries(static_cast<int16_t>(start), static_cast<int16_t>(last - start), inEntries);
        }
        tb.retI32(0);
    });
    reg("DSpContext_GetDisplayID", [](PPCToolbox& tb) {
        if (tb.argU32(1)) tb.mem_.write32(tb.argU32(1), 1u);
        tb.retI32(0);
    });
    reg("DSpGetFirstContext", [](PPCToolbox& tb) {
        uint32_t outCtx = tb.argU32(1);
        if (!tb.dspContextPtr_) {
            uint32_t ref = tb.mem_.newPtr(72u, true);
            DSpContextObj ctx;
            ctx.ref = ref; ctx.width = tb.mem_.screenWidth(); ctx.height = tb.mem_.screenHeight();
            tb.dspContexts_[ref] = ctx;
            tb.dspContextPtr_ = ref;
        }
        if (outCtx) tb.mem_.write32(outCtx, tb.dspContextPtr_);
        tb.retI32(0);
    });
    reg("DSpGetNextContext", [](PPCToolbox& tb) {
        if (tb.argU32(1)) tb.mem_.write32(tb.argU32(1), 0u);
        tb.retI32(-30444); // kDSpContextNotFoundErr (end of list)
    });
    reg("DSpCanUserSelectContext", [](PPCToolbox& tb) {
        if (tb.argU32(1)) tb.mem_.write8(tb.argU32(1), 0u);
        tb.retI32(0);
    });
    reg("DSpUserSelectContext", [](PPCToolbox& tb) {
        uint32_t outCtx = tb.argU32(3);
        if (outCtx) tb.mem_.write32(outCtx, tb.dspContextPtr_);
        tb.retI32(0);
    });
    reg("DSpProcessEvent", [](PPCToolbox& tb) {
        if (tb.argU32(1)) tb.mem_.write8(tb.argU32(1), 0u);
        tb.retI32(0);
    });

    // ---- OpenTransportLib / OpenTptInternetLib (Mac OS 7.5.5 Networking) ----
    struct OTHelper {
        enum : int32_t {
            kOTNoErr = 0,
            kOTBadReferenceErr = -3150,
            kOTBadNameErr = -3155,
            kOTNoDataErr = -3166
        };
        static bool parseIPv4(const std::string& s, uint32_t& outHost) {
            if (s == "localhost" || s == "LOCALHOST") { outHost = 0x7F000001u; return true; }
            unsigned a = 0, b = 0, c = 0, d = 0;
            char extra = 0;
            if (std::sscanf(s.c_str(), "%u.%u.%u.%u%c", &a, &b, &c, &d, &extra) == 4 &&
                a <= 255u && b <= 255u && c <= 255u && d <= 255u) {
                outHost = (a << 24) | (b << 16) | (c << 8) | d;
                return true;
            }
            return false;
        }
    };

    reg("InitOpenTransport",          [](PPCToolbox& tb) { tb.otInitialized_ = true; tb.retI32(0); });
    reg("InitOpenTransportUtilities", [](PPCToolbox& tb) { tb.otInitialized_ = true; tb.retI32(0); });
    reg("InitOpenTransportInContext", [](PPCToolbox& tb) {
        tb.otInitialized_ = true;
        if (tb.argU32(1)) tb.mem_.write32(tb.argU32(1), 0x0001u);
        tb.retI32(0);
    });
    reg("CloseOpenTransport", [](PPCToolbox& tb) {
        tb.otProviders_.clear();
        tb.otConfigs_.clear();
        tb.otInitialized_ = false;
    });
    reg("CloseOpenTransportInContext", [](PPCToolbox& tb) {
        tb.otProviders_.clear();
        tb.otConfigs_.clear();
        tb.otInitialized_ = false;
    });
    reg("OTCreateConfiguration", [](PPCToolbox& tb) {
        std::string path = tb.argU32(0) ? tb.readCString(tb.argU32(0), 256u) : "tcp";
        uint32_t cfg = tb.mem_.newPtr(32u, true);
        if (cfg) tb.otConfigs_[cfg] = path;
        tb.retU32(cfg);
    });
    reg("OTCloneConfiguration", [](PPCToolbox& tb) {
        uint32_t src = tb.argU32(0);
        auto it = tb.otConfigs_.find(src);
        uint32_t dst = tb.mem_.newPtr(32u, true);
        if (dst) tb.otConfigs_[dst] = (it != tb.otConfigs_.end()) ? it->second : "tcp";
        tb.retU32(dst);
    });
    reg("OTDestroyConfiguration", [](PPCToolbox& tb) {
        uint32_t cfg = tb.argU32(0);
        if (cfg && tb.otConfigs_.erase(cfg)) tb.mem_.disposePtr(cfg);
    });
    reg("OTOpenEndpoint", [](PPCToolbox& tb) {
        uint32_t cfgPtr  = tb.argU32(0);
        uint32_t infoPtr = tb.argU32(2);
        uint32_t errPtr  = tb.argU32(3);
        uint32_t ref = tb.mem_.newPtr(32u, true);
        if (!ref) {
            if (errPtr) tb.mem_.write32(errPtr, static_cast<uint32_t>(-108));
            tb.retU32(0u);
            return;
        }
        OTEndpointObj ep;
        ep.ref = ref;
        if (cfgPtr) {
            auto it = tb.otConfigs_.find(cfgPtr);
            if (it != tb.otConfigs_.end()) {
                ep.config = it->second;
                tb.otConfigs_.erase(it);
                tb.mem_.disposePtr(cfgPtr); // OT spec: OTOpenEndpoint consumes config!
            } else {
                ep.config = tb.readCString(cfgPtr, 128u);
            }
        }
        ep.state = 1; // T_UNBND
        ep.synchronous = true;
        ep.blocking = false;
        tb.otProviders_[ref] = ep;
        if (infoPtr) {
            tb.mem_.write32(infoPtr + 0u,  16u); // addr
            tb.mem_.write32(infoPtr + 4u,  64u); // options
            tb.mem_.write32(infoPtr + 8u,  static_cast<uint32_t>(-1)); // tsdu (infinite stream)
            tb.mem_.write32(infoPtr + 12u, 1u);  // etsdu
            tb.mem_.write32(infoPtr + 16u, 0u);  // connect
            tb.mem_.write32(infoPtr + 20u, 0u);  // discon
            tb.mem_.write32(infoPtr + 24u, 2u);  // servtype = T_COTS
            tb.mem_.write32(infoPtr + 28u, 0u);  // flags
        }
        if (errPtr) tb.mem_.write32(errPtr, 0u);
        tb.retU32(ref);
    });
    reg("OTAsyncOpenEndpoint", [](PPCToolbox& tb) { tb.retI32(0); });
    reg("OTOpenInternetServices", [](PPCToolbox& tb) {
        uint32_t cfgPtr = tb.argU32(0);
        uint32_t errPtr = tb.argU32(2);
        if (cfgPtr && tb.otConfigs_.erase(cfgPtr)) tb.mem_.disposePtr(cfgPtr);
        uint32_t ref = tb.mem_.newPtr(32u, true);
        if (ref) {
            OTEndpointObj svc;
            svc.ref = ref; svc.config = "inet"; svc.state = 2; svc.isInetSvc = true;
            tb.otProviders_[ref] = svc;
        }
        if (errPtr) tb.mem_.write32(errPtr, ref ? 0u : static_cast<uint32_t>(-108));
        tb.retU32(ref);
    });
    reg("OTCloseProvider", [](PPCToolbox& tb) {
        uint32_t ref = tb.argU32(0);
        if (!ref || !tb.otProviders_.erase(ref)) { tb.retI32(OTHelper::kOTBadReferenceErr); return; }
        tb.mem_.disposePtr(ref);
        tb.retI32(0);
    });
    reg("OTSetSynchronous", [](PPCToolbox& tb) {
        auto it = tb.otProviders_.find(tb.argU32(0));
        if (it == tb.otProviders_.end()) { tb.retI32(OTHelper::kOTBadReferenceErr); return; }
        it->second.synchronous = true;
        tb.retI32(0);
    });
    reg("OTSetAsynchronous", [](PPCToolbox& tb) {
        auto it = tb.otProviders_.find(tb.argU32(0));
        if (it == tb.otProviders_.end()) { tb.retI32(OTHelper::kOTBadReferenceErr); return; }
        it->second.synchronous = false;
        tb.retI32(0);
    });
    reg("OTIsSynchronous", [](PPCToolbox& tb) {
        auto it = tb.otProviders_.find(tb.argU32(0));
        tb.retU32((it != tb.otProviders_.end() && it->second.synchronous) ? 1u : 0u);
    });
    reg("OTSetBlocking", [](PPCToolbox& tb) {
        auto it = tb.otProviders_.find(tb.argU32(0));
        if (it == tb.otProviders_.end()) { tb.retI32(OTHelper::kOTBadReferenceErr); return; }
        it->second.blocking = true;
        tb.retI32(0);
    });
    reg("OTSetNonBlocking", [](PPCToolbox& tb) {
        auto it = tb.otProviders_.find(tb.argU32(0));
        if (it == tb.otProviders_.end()) { tb.retI32(OTHelper::kOTBadReferenceErr); return; }
        it->second.blocking = false;
        tb.retI32(0);
    });
    reg("OTIsBlocking", [](PPCToolbox& tb) {
        auto it = tb.otProviders_.find(tb.argU32(0));
        tb.retU32((it != tb.otProviders_.end() && it->second.blocking) ? 1u : 0u);
    });
    reg("OTGetEndpointState", [](PPCToolbox& tb) {
        auto it = tb.otProviders_.find(tb.argU32(0));
        if (it == tb.otProviders_.end()) { tb.retI32(OTHelper::kOTBadReferenceErr); return; }
        tb.retI32(it->second.state);
    });
    reg("OTBind", [](PPCToolbox& tb) {
        auto it = tb.otProviders_.find(tb.argU32(0));
        if (it == tb.otProviders_.end()) { tb.retI32(OTHelper::kOTBadReferenceErr); return; }
        it->second.state = 2; // T_IDLE
        tb.retI32(0);
    });
    reg("OTUnbind", [](PPCToolbox& tb) {
        auto it = tb.otProviders_.find(tb.argU32(0));
        if (it == tb.otProviders_.end()) { tb.retI32(OTHelper::kOTBadReferenceErr); return; }
        it->second.state = 1; // T_UNBND
        tb.retI32(0);
    });
    reg("OTConnect", [](PPCToolbox& tb) {
        auto it = tb.otProviders_.find(tb.argU32(0));
        if (it == tb.otProviders_.end()) { tb.retI32(OTHelper::kOTBadReferenceErr); return; }
        it->second.state = 5; // T_DATAXFER
        tb.retI32(0);
    });
    reg("OTSnd", [](PPCToolbox& tb) {
        auto it = tb.otProviders_.find(tb.argU32(0));
        if (it == tb.otProviders_.end()) { tb.retI32(OTHelper::kOTBadReferenceErr); return; }
        tb.retI32(tb.argI32(2));
    });
    reg("OTRcv", [](PPCToolbox& tb) {
        auto it = tb.otProviders_.find(tb.argU32(0));
        if (it == tb.otProviders_.end()) { tb.retI32(OTHelper::kOTBadReferenceErr); return; }
        tb.retI32(OTHelper::kOTNoDataErr);
    });
    reg("OTLook", [](PPCToolbox& tb) { tb.retI32(0); });
    reg("OTInetStringToAddress", [](PPCToolbox& tb) {
        // OTInetStringToAddress(InetSvcRef ref, char* name, InetHostInfo* hinfo)
        uint32_t namePtr  = tb.argU32(1);
        uint32_t hinfoPtr = tb.argU32(2);
        if (!namePtr || !hinfoPtr) { tb.retI32(OTHelper::kOTBadNameErr); return; }
        std::string name = tb.readCString(namePtr, 255u);
        uint32_t host = 0;
        if (!OTHelper::parseIPv4(name, host)) { tb.retI32(OTHelper::kOTBadNameErr); return; }
        tb.mem_.zeroBytes(hinfoPtr, 296u); // 256-byte name + 10 * 4-byte InetHost addrs
        size_t n = std::min<size_t>(name.size(), 255u);
        if (n > 0) tb.mem_.writeBytes(hinfoPtr, reinterpret_cast<const uint8_t*>(name.data()), static_cast<uint32_t>(n));
        tb.mem_.write32(hinfoPtr + 256u, host);
        tb.retI32(0);
    });
    reg("OTInetHostToString", [](PPCToolbox& tb) {
        uint32_t host = tb.argU32(0);
        uint32_t out  = tb.argU32(1);
        if (out) {
            char buf[32];
            int len = std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u",
                                    (host >> 24) & 0xFFu, (host >> 16) & 0xFFu,
                                    (host >> 8) & 0xFFu, host & 0xFFu);
            tb.mem_.writeBytes(out, reinterpret_cast<const uint8_t*>(buf), static_cast<uint32_t>(len + 1));
        }
    });
    reg("OTInitInetAddress", [](PPCToolbox& tb) {
        uint32_t addrPtr = tb.argU32(0);
        uint16_t port    = tb.argU16(1);
        uint32_t host    = tb.argU32(2);
        if (addrPtr) {
            tb.mem_.zeroBytes(addrPtr, 16u);
            tb.mem_.write16(addrPtr + 0u, 2u); // AF_INET
            tb.mem_.write16(addrPtr + 2u, port);
            tb.mem_.write32(addrPtr + 4u, host);
        }
    });
    reg("OTAlloc", [](PPCToolbox& tb) {
        uint32_t errPtr = tb.argU32(3);
        uint32_t p = tb.mem_.newPtr(128u, true);
        if (errPtr) tb.mem_.write32(errPtr, p ? 0u : static_cast<uint32_t>(-108));
        tb.retU32(p);
    });
    reg("OTFree", [](PPCToolbox& tb) {
        if (tb.argU32(0)) tb.mem_.disposePtr(tb.argU32(0));
        tb.retI32(0);
    });
    reg("OTMemzero", [](PPCToolbox& tb) { tb.mem_.zeroBytes(tb.argU32(0), tb.argU32(1)); });
    reg("OTMemcpy",  [](PPCToolbox& tb) { tb.mem_.blockMove(tb.argU32(1), tb.argU32(0), tb.argU32(2)); });
    reg("OTStrLength", [](PPCToolbox& tb) {
        std::string s = tb.argU32(0) ? tb.readCString(tb.argU32(0), 4096u) : std::string();
        tb.retU32(static_cast<uint32_t>(s.size()));
    });
    reg("GetSharedLibrary", [](PPCToolbox& tb) {
        if (tb.argU32(3)) tb.mem_.write32(tb.argU32(3), 1u); // connID
        if (tb.argU32(4)) tb.mem_.write32(tb.argU32(4), 0u); // mainAddr
        tb.retI16(0);
    });
    reg("FindSymbol", [](PPCToolbox& tb) {
        std::string sym = tb.mem_.readPString(tb.argU32(1));
        uint32_t tvec = 0;
        tb.registerImportStub("DynamicCFM", sym, nullptr, &tvec);
        if (tb.argU32(2)) tb.mem_.write32(tb.argU32(2), tvec);
        if (tb.argU32(3)) tb.mem_.write8(tb.argU32(3), kPEFTVectorSymbol);
        tb.retI16(0);
    });
    reg("CloseConnection", [](PPCToolbox& tb) { tb.retI16(0); });

    // ---- Mac OS 7.5.5 Alias Manager (Aliases.h) & Navigation Services (Navigation.h) ----
    struct AliasNavHelper {
        enum : uint32_t { kAliasMagic = 0x434D414Cu, kAliasRecSize = 512u }; // 'CMAL'

        static bool writeAliasRecord(PPCToolbox& tb, uint32_t aliasH, int16_t vRef, int32_t parID,
                                     const std::string& fileName, const std::string& fullPathIn,
                                     const std::string& zoneName, const std::string& serverName) {
            if (!aliasH) return false;
            if (tb.mem_.getHandleSize(aliasH) < kAliasRecSize) {
                if (!tb.mem_.setHandleSize(aliasH, kAliasRecSize)) return false;
            }
            uint32_t p = tb.mem_.derefHandle(aliasH);
            if (!p) return false;
            tb.mem_.zeroBytes(p, kAliasRecSize);
            std::string volName = tb.vfs_.volumeName();
            std::string parentName;
            if (const auto* pNode = tb.vfs_.findNodeById(parID)) {
                if (pNode->id != MacVFS::ROOT_DIR_ID) parentName = pNode->name;
            }
            std::string fullPath = fullPathIn;
            if (fullPath.empty()) {
                std::vector<std::string> parts;
                if (!fileName.empty()) parts.push_back(fileName);
                int32_t cur = parID;
                for (int depth = 0; depth < 32 && cur > 0 && cur != MacVFS::ROOT_DIR_ID; ++depth) {
                    const auto* dn = tb.vfs_.findNodeById(cur);
                    if (!dn) break;
                    parts.push_back(dn->name);
                    cur = dn->parentId;
                }
                fullPath = volName;
                for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
                    fullPath.push_back(':');
                    fullPath.append(*it);
                }
            }
            tb.mem_.write32(p + 0u, 0u);                                    // userType
            tb.mem_.write16(p + 4u, static_cast<uint16_t>(kAliasRecSize));  // aliasSize
            tb.mem_.write32(p + 6u, kAliasMagic);                           // magic 'CMAL'
            tb.mem_.write16(p + 10u, static_cast<uint16_t>(vRef));          // vRefNum
            tb.mem_.write32(p + 12u, static_cast<uint32_t>(parID));         // parID
            tb.mem_.writePString(p + 16u, volName, 31);                     // volName
            tb.mem_.writePString(p + 48u, fileName, 63);                    // fileName
            tb.mem_.writePString(p + 112u, parentName, 63);                 // parentName
            tb.mem_.writePString(p + 176u, zoneName, 32);                   // zoneName
            tb.mem_.writePString(p + 210u, serverName, 31);                 // serverName
            tb.mem_.writePString(p + 244u, fullPath, 255);                  // fullPath
            // Target identity for moved / renamed resolution: node ID + Finder type/creator
            if (const auto* tn = fileName.empty() ? nullptr : tb.vfs_.resolveNode(vRef, parID, fileName)) {
                tb.mem_.write32(p + 500u, static_cast<uint32_t>(tn->id));
                tb.mem_.write32(p + 504u, tn->fileType);
                tb.mem_.write32(p + 508u, tn->creator);
            }
            return true;
        }

        // Decoded alias (PPC 'CMAL' handles or 68k 'ALIS' records inside Finder alias files)
        struct Info {
            int16_t vRef = MacVFS::DEFAULT_VREFNUM;
            int32_t parID = MacVFS::ROOT_DIR_ID;
            int32_t nodeId = 0;
            uint32_t fileType = 0, creator = 0;
            std::string name, fullPath, zone, server;
        };
        static bool readInfo(PPCToolbox& tb, uint32_t aliasH, Info& out) {
            if (!aliasH || tb.mem_.getHandleSize(aliasH) < kAliasRecSize) return false;
            uint32_t p = tb.mem_.derefHandle(aliasH);
            if (!p || tb.mem_.read32(p + 6u) != kAliasMagic) return false;
            out.vRef     = static_cast<int16_t>(tb.mem_.read16(p + 10u));
            out.parID    = static_cast<int32_t>(tb.mem_.read32(p + 12u));
            out.name     = tb.mem_.readPString(p + 48u);
            out.zone     = tb.mem_.readPString(p + 176u);
            out.server   = tb.mem_.readPString(p + 210u);
            out.fullPath = tb.mem_.readPString(p + 244u);
            out.nodeId   = static_cast<int32_t>(tb.mem_.read32(p + 500u));
            out.fileType = tb.mem_.read32(p + 504u);
            out.creator  = tb.mem_.read32(p + 508u);
            return true;
        }
        static bool parseAliasBytes(const std::vector<uint8_t>& d, Info& out) {
            auto be16 = [&](size_t o) { return static_cast<uint16_t>((d[o] << 8) | d[o + 1]); };
            auto be32 = [&](size_t o) {
                return (uint32_t(d[o]) << 24) | (uint32_t(d[o + 1]) << 16) | (uint32_t(d[o + 2]) << 8) | d[o + 3];
            };
            if (d.size() < 24u) return false;
            uint32_t magic = be32(6);
            if (magic == kAliasMagic && d.size() >= 500u) {
                auto pstr = [&](size_t o) { size_t n = std::min<size_t>(d[o], d.size() - o - 1); return std::string(reinterpret_cast<const char*>(&d[o + 1]), n); };
                out.vRef = static_cast<int16_t>(be16(10)); out.parID = static_cast<int32_t>(be32(12));
                out.name = pstr(48); out.fullPath = pstr(244);
                if (d.size() >= 512u) { out.nodeId = static_cast<int32_t>(be32(500)); out.fileType = be32(504); out.creator = be32(508); }
                return true;
            }
            if (magic != 0x414C4953u) return false; // 68k Toolbox 'ALIS' serialized record
            size_t off = 10;
            uint16_t ver = be16(off); off += 2;
            out.vRef = static_cast<int16_t>(be16(off)); off += 2;
            out.nodeId = static_cast<int32_t>(be32(off)); off += 4;
            out.parID = static_cast<int32_t>(be32(off)); off += 4;
            off += 2; // isDir
            auto getStr = [&](std::string& s) {
                if (off + 2 > d.size()) return false;
                size_t n = be16(off); off += 2;
                if (off + n > d.size()) return false;
                s.assign(reinterpret_cast<const char*>(&d[off]), n); off += n;
                return true;
            };
            std::string vol;
            if (!getStr(out.name) || !getStr(out.fullPath) || !getStr(vol)) return false;
            if (ver >= 3 && off + 8 <= d.size()) { out.fileType = be32(off); out.creator = be32(off + 4); }
            return true;
        }
        // Candidate targets in Alias Manager search order. method: 1 = parent + name (exact),
        // 2 = full path, 3 = node ID, 4 = same name elsewhere on the volume, 5 = unique type/creator in folder
        static std::vector<std::pair<const MacVFS::VfsNode*, int>> candidates(PPCToolbox& tb, const Info& a) {
            std::vector<std::pair<const MacVFS::VfsNode*, int>> out;
            auto add = [&](const MacVFS::VfsNode* n, int m) {
                if (!n || n->id == MacVFS::ROOT_DIR_ID) return;
                for (const auto& c : out) if (c.first->id == n->id) return;
                out.emplace_back(n, m);
            };
            int16_t vRef = a.vRef ? a.vRef : static_cast<int16_t>(MacVFS::DEFAULT_VREFNUM);
            if (!a.name.empty()) add(tb.vfs_.resolveNode(vRef, a.parID, a.name), 1);
            if (!a.fullPath.empty()) add(tb.vfs_.resolveNode(MacVFS::DEFAULT_VREFNUM, MacVFS::ROOT_DIR_ID, a.fullPath), 2);
            if (a.nodeId > 0) add(tb.vfs_.findNodeById(a.nodeId), 3);
            if (!a.name.empty()) {
                std::vector<int32_t> stack{MacVFS::ROOT_DIR_ID};
                size_t visited = 0;
                while (!stack.empty() && visited < 20000u) {
                    int32_t dir = stack.back(); stack.pop_back();
                    for (const auto* ch : tb.vfs_.listChildren(dir)) {
                        ++visited;
                        if (ch->name == a.name) add(ch, 4);
                        if (ch->isDir) stack.push_back(ch->id);
                    }
                }
            }
            if (a.fileType != 0) {
                const MacVFS::VfsNode* only = nullptr;
                int count = 0;
                for (const auto* ch : tb.vfs_.listChildren(a.parID)) {
                    if (!ch->isDir && ch->fileType == a.fileType && ch->creator == a.creator) { only = ch; ++count; }
                }
                if (count == 1) add(only, 5);
            }
            return out;
        }
        static void writeSpec(PPCToolbox& tb, uint32_t spec, int16_t vRef, int32_t parID, const std::string& name) {
            if (!spec) return;
            tb.mem_.write16(spec + 0u, static_cast<uint16_t>(vRef));
            tb.mem_.write32(spec + 2u, static_cast<uint32_t>(parID));
            tb.mem_.writePString(spec + 6u, name, 63);
        }

        static void createAliasFromSpec(PPCToolbox& tb, uint32_t targetSpec, uint32_t aliasOut) {
            if (!targetSpec || !aliasOut) { tb.retI16(MacVFS::paramErr); return; }
            int16_t vRef = static_cast<int16_t>(tb.mem_.read16(targetSpec + 0u));
            int32_t parID = static_cast<int32_t>(tb.mem_.read32(targetSpec + 2u));
            std::string name = tb.mem_.readPString(targetSpec + 6u);
            if (vRef == 0) vRef = MacVFS::DEFAULT_VREFNUM;
            if (parID == 0) parID = MacVFS::ROOT_DIR_ID;
            uint32_t h = tb.mem_.newHandle(kAliasRecSize, true);
            if (!h || !writeAliasRecord(tb, h, vRef, parID, name, "", "", "")) {
                if (h) tb.mem_.disposeHandle(h);
                tb.mem_.write32(aliasOut, 0u);
                tb.retI16(-108); // memFullErr
                return;
            }
            tb.mem_.write32(aliasOut, h);
            tb.retI16(0);
        }

        static void resolveAliasImpl(PPCToolbox& tb) {
            uint32_t aliasH = tb.argU32(1);
            uint32_t targetOut = tb.argU32(2);
            uint32_t changedOut = tb.argU32(3);
            if (!aliasH || !targetOut || tb.mem_.getHandleSize(aliasH) < kAliasRecSize) {
                tb.retI16(MacVFS::paramErr);
                return;
            }
            uint32_t p = tb.mem_.derefHandle(aliasH);
            if (!p || tb.mem_.read32(p + 6u) != kAliasMagic) {
                tb.retI16(MacVFS::paramErr);
                return;
            }
            Info a;
            readInfo(tb, aliasH, a);
            auto cands = candidates(tb, a);
            const MacVFS::VfsNode* node = cands.empty() ? nullptr : cands.front().first;
            bool changed = false;
            int16_t vRef = a.vRef;
            int32_t parID = a.parID;
            std::string name = a.name;
            if (node && cands.front().second != 1) {
                // Found by full path / node ID / search: report wasChanged and refresh the record
                vRef  = MacVFS::DEFAULT_VREFNUM;
                parID = node->parentId;
                name  = node->name;
                changed = true;
                writeAliasRecord(tb, aliasH, vRef, parID, name, cands.front().second == 2 ? a.fullPath : std::string(),
                                 a.zone, a.server);
            }
            writeSpec(tb, targetOut, vRef, parID, name);
            if (changedOut) tb.mem_.write8(changedOut, changed ? 1u : 0u);
            tb.retI16(node ? 0 : MacVFS::fnfErr);
        }

        // Follow a Finder alias file (kIsAlias + 'alis' 0) to its target; returns false if not an alias file
        static bool followAliasFile(PPCToolbox& tb, const MacVFS::VfsNode* n, const MacVFS::VfsNode*& target) {
            target = nullptr;
            if (!n || n->isDir || !(n->finderFlags & 0x8000u) || n->resFork.empty()) return false;
            ResourceFork rf;
            if (!rf.parse(n->resFork)) return true;
            const ResourceEntry* e = rf.find(fourCC("alis"), 0);
            Info a;
            if (!e || !parseAliasBytes(e->data, a)) return true;
            auto cands = candidates(tb, a);
            if (!cands.empty()) target = cands.front().first;
            return true;
        }
        // ResolveAliasFile[WithMountFlags](FSSpec* theSpec, Boolean chains, Boolean* targetIsFolder, Boolean* wasAliased)
        static void resolveAliasFileImpl(PPCToolbox& tb) {
            uint32_t spec = tb.argU32(0);
            bool chains = tb.argBool(1);
            uint32_t isFolderOut = tb.argU32(2), wasAliasedOut = tb.argU32(3);
            if (isFolderOut) tb.mem_.write8(isFolderOut, 0u);
            if (wasAliasedOut) tb.mem_.write8(wasAliasedOut, 0u);
            if (!spec) { tb.retI16(MacVFS::paramErr); return; }
            int16_t vRef = static_cast<int16_t>(tb.mem_.read16(spec));
            int32_t parID = static_cast<int32_t>(tb.mem_.read32(spec + 2u));
            const MacVFS::VfsNode* n = tb.vfs_.resolveNode(vRef ? vRef : static_cast<int16_t>(MacVFS::DEFAULT_VREFNUM),
                                                           parID ? parID : MacVFS::ROOT_DIR_ID,
                                                           tb.mem_.readPString(spec + 6u));
            if (!n) { tb.retI16(MacVFS::fnfErr); return; }
            bool aliased = false;
            for (int hop = 0; hop < 10; ++hop) {
                const MacVFS::VfsNode* target = nullptr;
                if (!followAliasFile(tb, n, target)) break;
                if (!target) { tb.retI16(MacVFS::fnfErr); return; }
                aliased = true;
                n = target;
                writeSpec(tb, spec, MacVFS::DEFAULT_VREFNUM, n->parentId, n->name);
                if (!chains) break;
            }
            if (isFolderOut) tb.mem_.write8(isFolderOut, n->isDir ? 1u : 0u);
            if (wasAliasedOut) tb.mem_.write8(wasAliasedOut, aliased ? 1u : 0u);
            tb.retI16(0);
        }

        static PPCAppleEventDesc makeFssAEDesc(int16_t vRef, int32_t parID, const std::string& name) {
            PPCAppleEventDesc item;
            item.descType = fourCC("fss ");
            item.data.assign(70u, 0u);
            item.data[0] = static_cast<uint8_t>((static_cast<uint16_t>(vRef) >> 8) & 0xFFu);
            item.data[1] = static_cast<uint8_t>(static_cast<uint16_t>(vRef) & 0xFFu);
            uint32_t uPar = static_cast<uint32_t>(parID);
            item.data[2] = static_cast<uint8_t>((uPar >> 24) & 0xFFu);
            item.data[3] = static_cast<uint8_t>((uPar >> 16) & 0xFFu);
            item.data[4] = static_cast<uint8_t>((uPar >> 8) & 0xFFu);
            item.data[5] = static_cast<uint8_t>(uPar & 0xFFu);
            size_t n = std::min<size_t>(name.size(), 63u);
            item.data[6] = static_cast<uint8_t>(n);
            if (n > 0) std::memcpy(item.data.data() + 7, name.data(), n);
            return item;
        }
    };

    reg("NewAlias", [](PPCToolbox& tb) {
        AliasNavHelper::createAliasFromSpec(tb, tb.argU32(1), tb.argU32(2));
    });
    reg("NewAliasMinimal", [](PPCToolbox& tb) {
        AliasNavHelper::createAliasFromSpec(tb, tb.argU32(0), tb.argU32(1));
    });
    reg("NewAliasMinimalFromFullPath", [](PPCToolbox& tb) {
        int16_t pathLen = tb.argI16(0);
        uint32_t pathPtr = tb.argU32(1);
        uint32_t zonePtr = tb.argU32(2);
        uint32_t srvPtr  = tb.argU32(3);
        uint32_t aliasOut = tb.argU32(4);
        if (!pathPtr || pathLen <= 0 || !aliasOut) { tb.retI16(MacVFS::paramErr); return; }
        std::string fullPath(static_cast<size_t>(pathLen), '\0');
        tb.mem_.readBytes(pathPtr, &fullPath[0], static_cast<uint32_t>(pathLen));
        std::string zone = zonePtr ? tb.mem_.readPString(zonePtr) : "";
        std::string srv  = srvPtr  ? tb.mem_.readPString(srvPtr)  : "";
        int32_t parID = MacVFS::ROOT_DIR_ID;
        std::string leaf;
        if (tb.vfs_.resolveParentAndName(MacVFS::DEFAULT_VREFNUM, MacVFS::ROOT_DIR_ID, fullPath, parID, leaf) != 0) {
            size_t pos = fullPath.find_last_of(':');
            leaf = (pos != std::string::npos) ? fullPath.substr(pos + 1) : fullPath;
            parID = MacVFS::ROOT_DIR_ID;
        }
        uint32_t h = tb.mem_.newHandle(AliasNavHelper::kAliasRecSize, true);
        if (!h || !AliasNavHelper::writeAliasRecord(tb, h, MacVFS::DEFAULT_VREFNUM, parID, leaf, fullPath, zone, srv)) {
            if (h) tb.mem_.disposeHandle(h);
            tb.mem_.write32(aliasOut, 0u);
            tb.retI16(-108);
            return;
        }
        tb.mem_.write32(aliasOut, h);
        tb.retI16(0);
    });
    reg("ResolveAlias",               &AliasNavHelper::resolveAliasImpl);
    reg("ResolveAliasWithMountFlags", &AliasNavHelper::resolveAliasImpl);
    reg("ResolveAliasFile",               &AliasNavHelper::resolveAliasFileImpl);
    reg("ResolveAliasFileWithMountFlags", &AliasNavHelper::resolveAliasFileImpl);
    // MatchAlias(fromFile, rulesMask, alias, short* aliasCount, FSSpec* aliasList, Boolean* needsUpdate, filter, data)
    reg("MatchAlias", [](PPCToolbox& tb) {
        uint32_t rules = tb.argU32(1), aliasH = tb.argU32(2), countP = tb.argU32(3);
        uint32_t listP = tb.argU32(4), needsUpdP = tb.argU32(5);
        AliasNavHelper::Info a;
        if (!countP || !listP || !AliasNavHelper::readInfo(tb, aliasH, a)) { tb.retI16(MacVFS::paramErr); return; }
        int maxOut = std::clamp<int>(static_cast<int16_t>(tb.mem_.read16(countP)), 1, 64);
        auto cands = AliasNavHelper::candidates(tb, a);
        const bool searchMore = (rules & 0x0200u) != 0; // kARMSearchMore: report every plausible match
        int n = 0;
        for (const auto& c : cands) {
            if (n >= maxOut || (!searchMore && n >= 1)) break;
            AliasNavHelper::writeSpec(tb, listP + static_cast<uint32_t>(n) * 70u, MacVFS::DEFAULT_VREFNUM,
                                      c.first->parentId, c.first->name);
            ++n;
        }
        tb.mem_.write16(countP, static_cast<uint16_t>(n));
        if (needsUpdP) tb.mem_.write8(needsUpdP, (!cands.empty() && cands.front().second != 1) ? 1u : 0u);
        tb.retI16(n > 0 ? 0 : MacVFS::fnfErr);
    });
    // IsAliasFile(const FSSpec*, Boolean* aliasFileFlag, Boolean* folderFlag)
    reg("IsAliasFile", [](PPCToolbox& tb) {
        uint32_t spec = tb.argU32(0), aliasP = tb.argU32(1), folderP = tb.argU32(2);
        if (aliasP) tb.mem_.write8(aliasP, 0u);
        if (folderP) tb.mem_.write8(folderP, 0u);
        if (!spec) { tb.retI16(MacVFS::paramErr); return; }
        int16_t vRef = static_cast<int16_t>(tb.mem_.read16(spec));
        int32_t parID = static_cast<int32_t>(tb.mem_.read32(spec + 2u));
        const auto* n = tb.vfs_.resolveNode(vRef ? vRef : static_cast<int16_t>(MacVFS::DEFAULT_VREFNUM),
                                            parID ? parID : MacVFS::ROOT_DIR_ID, tb.mem_.readPString(spec + 6u));
        if (!n) { tb.retI16(MacVFS::fnfErr); return; }
        if (aliasP) tb.mem_.write8(aliasP, (!n->isDir && (n->finderFlags & 0x8000u)) ? 1u : 0u);
        if (folderP) tb.mem_.write8(folderP, n->isDir ? 1u : 0u);
        tb.retI16(0);
    });
    reg("GetAliasInfo", [](PPCToolbox& tb) {
        uint32_t aliasH = tb.argU32(0);
        int16_t index   = tb.argI16(1);
        uint32_t strOut = tb.argU32(2);
        if (!aliasH || !strOut || tb.mem_.getHandleSize(aliasH) < AliasNavHelper::kAliasRecSize) {
            tb.retI16(MacVFS::paramErr);
            return;
        }
        uint32_t p = tb.mem_.derefHandle(aliasH);
        if (!p || tb.mem_.read32(p + 6u) != AliasNavHelper::kAliasMagic) {
            tb.retI16(MacVFS::paramErr);
            return;
        }
        std::string result;
        if (index == -3)      result = tb.mem_.readPString(p + 176u); // asiZoneName
        else if (index == -2) result = tb.mem_.readPString(p + 210u); // asiServerName
        else if (index == -1) result = tb.mem_.readPString(p + 16u);  // asiVolumeName
        else if (index == 0)  result = tb.mem_.readPString(p + 48u);  // asiAliasName
        else if (index == 1)  result = tb.mem_.readPString(p + 112u); // asiParentName
        else if (index > 1) {
            int32_t cur = static_cast<int32_t>(tb.mem_.read32(p + 12u));
            for (int step = 1; step < index && cur > 0 && cur != MacVFS::ROOT_DIR_ID; ++step) {
                const auto* dn = tb.vfs_.findNodeById(cur);
                if (!dn) { cur = 0; break; }
                cur = dn->parentId;
            }
            if (cur > 0 && cur != MacVFS::ROOT_DIR_ID) {
                if (const auto* dn = tb.vfs_.findNodeById(cur)) result = dn->name;
            }
        }
        tb.mem_.writePString(strOut, result, 63);
        tb.retI16(0);
    });
    reg("UpdateAlias", [](PPCToolbox& tb) {
        uint32_t targetSpec = tb.argU32(1);
        uint32_t aliasH     = tb.argU32(2);
        uint32_t changedOut = tb.argU32(3);
        if (!targetSpec || !aliasH || tb.mem_.getHandleSize(aliasH) < AliasNavHelper::kAliasRecSize) {
            tb.retI16(MacVFS::paramErr);
            return;
        }
        uint32_t p = tb.mem_.derefHandle(aliasH);
        if (!p || tb.mem_.read32(p + 6u) != AliasNavHelper::kAliasMagic) {
            tb.retI16(MacVFS::paramErr);
            return;
        }
        int16_t oldVRef  = static_cast<int16_t>(tb.mem_.read16(p + 10u));
        int32_t oldParID = static_cast<int32_t>(tb.mem_.read32(p + 12u));
        std::string oldName  = tb.mem_.readPString(p + 48u);
        std::string zoneName = tb.mem_.readPString(p + 176u);
        std::string srvName  = tb.mem_.readPString(p + 210u);

        int16_t newVRef  = static_cast<int16_t>(tb.mem_.read16(targetSpec + 0u));
        int32_t newParID = static_cast<int32_t>(tb.mem_.read32(targetSpec + 2u));
        std::string newName = tb.mem_.readPString(targetSpec + 6u);
        if (newVRef == 0) newVRef = MacVFS::DEFAULT_VREFNUM;
        if (newParID == 0) newParID = MacVFS::ROOT_DIR_ID;

        bool changed = (oldVRef != newVRef || oldParID != newParID || oldName != newName);
        if (changed) {
            AliasNavHelper::writeAliasRecord(tb, aliasH, newVRef, newParID, newName, "", zoneName, srvName);
        }
        if (changedOut) tb.mem_.write8(changedOut, changed ? 1u : 0u);
        tb.retI16(0);
    });

    reg("NavLoad",              [](PPCToolbox& tb) { tb.retI16(0); });
    reg("NavUnload",            [](PPCToolbox& tb) { tb.retI16(0); });
    reg("NavServicesAvailable", [](PPCToolbox& tb) { tb.retBool(true); });
    reg("NavLibraryVersion",    [](PPCToolbox& tb) { tb.retU32(0x02008000u); }); // Navigation Services 2.0
    reg("NavGetDefaultDialogOptions", [](PPCToolbox& tb) {
        uint32_t optPtr = tb.argU32(0);
        if (!optPtr) { tb.retI16(MacVFS::paramErr); return; }
        tb.mem_.zeroBytes(optPtr, 1554u);
        tb.mem_.write16(optPtr + 0u, 0u);          // version = kNavDialogOptionsVersion
        tb.mem_.write32(optPtr + 2u, 0x000000E4u); // kNavDefaultNavDlogOptions
        tb.mem_.write16(optPtr + 6u, 0xFFFFu);     // location.v = -1
        tb.mem_.write16(optPtr + 8u, 0xFFFFu);     // location.h = -1
        tb.mem_.writePString(optPtr + 10u, tb.appName_.empty() ? "ClassicMac" : tb.appName_, 255);
        tb.retI16(0);
    });
    reg("NavGetFile", [](PPCToolbox& tb) {
        uint32_t defLocPtr = tb.argU32(0);
        uint32_t replyPtr  = tb.argU32(1);
        if (!replyPtr) { tb.retI16(MacVFS::paramErr); return; }
        tb.mem_.zeroBytes(replyPtr, 24u);

        int32_t searchDir = tb.vfs_.appDirID();
        if (defLocPtr && tb.mem_.read32(defLocPtr) == fourCC("fss ")) {
            uint32_t dh = tb.mem_.read32(defLocPtr + 4u);
            auto it = tb.aeDescs_.find(dh);
            if (it != tb.aeDescs_.end() && it->second.data.size() >= 6u) {
                int32_t par = static_cast<int32_t>(
                    (uint32_t(it->second.data[2]) << 24) | (uint32_t(it->second.data[3]) << 16) |
                    (uint32_t(it->second.data[4]) << 8)  |  uint32_t(it->second.data[5]));
                if (tb.vfs_.findNodeById(par)) searchDir = par;
            }
        }

        const MacVFS::VfsNode* picked = nullptr;
        auto pickFromDir = [&](int32_t dirId) {
            auto children = tb.vfs_.listChildren(dirId);
            for (const auto* ch : children) {
                if (!ch->isDir && ch->fileType != fourCC("APPL")) { picked = ch; return; }
            }
            for (const auto* ch : children) {
                if (!ch->isDir) { picked = ch; return; }
            }
        };
        pickFromDir(searchDir);
        if (!picked && searchDir != MacVFS::ROOT_DIR_ID) pickFromDir(MacVFS::ROOT_DIR_ID);

        int16_t vRef  = MacVFS::DEFAULT_VREFNUM;
        int32_t parID = picked ? picked->parentId : searchDir;
        std::string fname = picked ? picked->name : "Untitled";

        PPCAppleEventDesc listDesc;
        listDesc.descType = fourCC("list");
        listDesc.items.push_back(AliasNavHelper::makeFssAEDesc(vRef, parID, fname));

        tb.mem_.write16(replyPtr + 0u, 0u); // version
        tb.mem_.write8(replyPtr + 2u, 1u);  // validRecord = true
        tb.mem_.write8(replyPtr + 3u, 0u);  // replacing = false
        tb.mem_.write8(replyPtr + 4u, 0u);  // isStationery = false
        tb.mem_.write8(replyPtr + 5u, 0u);  // translationNeeded = false
        tb.allocAEDesc(listDesc, replyPtr + 6u);
        tb.retI16(0);
    });
    reg("NavPutFile", [](PPCToolbox& tb) {
        uint32_t defLocPtr = tb.argU32(0);
        uint32_t replyPtr  = tb.argU32(1);
        uint32_t optPtr    = tb.argU32(2);
        if (!replyPtr) { tb.retI16(MacVFS::paramErr); return; }
        tb.mem_.zeroBytes(replyPtr, 24u);

        int32_t targetDir = tb.vfs_.appDirID();
        if (defLocPtr && tb.mem_.read32(defLocPtr) == fourCC("fss ")) {
            uint32_t dh = tb.mem_.read32(defLocPtr + 4u);
            auto it = tb.aeDescs_.find(dh);
            if (it != tb.aeDescs_.end() && it->second.data.size() >= 6u) {
                int32_t par = static_cast<int32_t>(
                    (uint32_t(it->second.data[2]) << 24) | (uint32_t(it->second.data[3]) << 16) |
                    (uint32_t(it->second.data[4]) << 8)  |  uint32_t(it->second.data[5]));
                if (tb.vfs_.findNodeById(par)) targetDir = par;
            }
        }
        std::string fname = optPtr ? tb.mem_.readPString(optPtr + 1034u) : "";
        if (fname.empty()) fname = "Untitled";
        bool exists = (tb.vfs_.resolveNode(MacVFS::DEFAULT_VREFNUM, targetDir, fname) != nullptr);

        PPCAppleEventDesc listDesc;
        listDesc.descType = fourCC("list");
        listDesc.items.push_back(AliasNavHelper::makeFssAEDesc(MacVFS::DEFAULT_VREFNUM, targetDir, fname));

        tb.mem_.write16(replyPtr + 0u, 0u);               // version
        tb.mem_.write8(replyPtr + 2u, 1u);                // validRecord = true
        tb.mem_.write8(replyPtr + 3u, exists ? 1u : 0u);  // replacing
        tb.mem_.write8(replyPtr + 4u, 0u);                // isStationery
        tb.mem_.write8(replyPtr + 5u, 0u);                // translationNeeded
        tb.allocAEDesc(listDesc, replyPtr + 6u);
        tb.retI16(0);
    });
    reg("NavDisposeReply", [](PPCToolbox& tb) {
        uint32_t replyPtr = tb.argU32(0);
        if (replyPtr) {
            uint32_t dh = tb.mem_.read32(replyPtr + 10u);
            if (dh) {
                tb.aeDescs_.erase(dh);
                tb.mem_.disposeHandle(dh);
            }
            tb.mem_.write8(replyPtr + 2u, 0u);
            tb.mem_.write32(replyPtr + 6u, fourCC("null"));
            tb.mem_.write32(replyPtr + 10u, 0u);
        }
        tb.retI16(0);
    });

    // ---- Mac OS 7.5.5 Control Strip Manager (ControlStrip.h) ----
    reg("SBIsControlStripVisible", [](PPCToolbox& tb) {
        tb.retBool(tb.controlStripVisible_);
    });
    reg("SBShowHideControlStrip", [](PPCToolbox& tb) {
        tb.controlStripVisible_ = tb.argBool(0);
    });
    reg("SBGetShowHideHotKey", [](PPCToolbox& tb) {
        uint32_t modPtr = tb.argU32(0);
        uint32_t keyPtr = tb.argU32(1);
        if (modPtr) tb.mem_.write16(modPtr, 0x1100u); // cmdKey | controlKey
        if (keyPtr) tb.mem_.write8(keyPtr, 0x01u);    // ADB 'S'
        tb.retI16(0);
    });
    reg("SBSetShowHideHotKey", [](PPCToolbox& tb) {
        tb.retI16(0);
    });

    // ---- Mac OS 7.5.5 Display Manager (Displays.h / Video.h) ----
    reg("DMGetFirstScreenDevice", [](PPCToolbox& tb) {
        uint32_t gd = tb.cqd_.mainGDevice();
        if (!gd) {
            tb.cqd_.initMainDevice(static_cast<int>(tb.mem_.screenWidth()),
                                   static_cast<int>(tb.mem_.screenHeight()),
                                   tb.mem_.indexedColorMode() ? 8 : 1);
            gd = tb.cqd_.mainGDevice();
        }
        tb.retU32(gd);
    });
    reg("DMGetNextScreenDevice", [](PPCToolbox& tb) {
        tb.retU32(0u); // Single virtual display
    });
    reg("DMGetDisplayMode", [](PPCToolbox& tb) {
        uint32_t swPtr = tb.argU32(1);
        if (!swPtr) { tb.retI16(MacVFS::paramErr); return; }
        uint16_t csMode = tb.mem_.indexedColorMode() ? 0x0083u
                        : (tb.qd_.colorMode() ? 0x0085u : 0x0080u);
        uint32_t csData = (tb.mem_.screenWidth() << 16) | (tb.mem_.screenHeight() & 0xFFFFu);
        tb.mem_.write16(swPtr + 0u, csMode);
        tb.mem_.write32(swPtr + 2u, csData);
        tb.mem_.write16(swPtr + 6u, 0u);
        tb.mem_.write32(swPtr + 8u, tb.mem_.activeScreenBase());
        tb.mem_.write32(swPtr + 12u, 0u);
        tb.retI16(0);
    });
    reg("DMGetGDeviceByDisplayID", [](PPCToolbox& tb) {
        uint32_t dispID   = tb.argU32(0);
        uint32_t outGdPtr = tb.argU32(1);
        bool failToMain   = tb.argBool(2);
        if (!outGdPtr) { tb.retI16(MacVFS::paramErr); return; }
        uint32_t gd = tb.cqd_.mainGDevice();
        if (!gd) {
            tb.cqd_.initMainDevice(static_cast<int>(tb.mem_.screenWidth()),
                                   static_cast<int>(tb.mem_.screenHeight()),
                                   tb.mem_.indexedColorMode() ? 8 : 1);
            gd = tb.cqd_.mainGDevice();
        }
        if (dispID == 0u || dispID == 1u || failToMain) {
            tb.mem_.write32(outGdPtr, gd);
            tb.retI16(0);
        } else {
            tb.mem_.write32(outGdPtr, 0u);
            tb.retI16(-6220); // kDMDisplayNotFoundErr
        }
    });
    reg("DMGetDisplayIDByGDevice", [](PPCToolbox& tb) {
        uint32_t outIdPtr = tb.argU32(1);
        if (!outIdPtr) { tb.retI16(MacVFS::paramErr); return; }
        tb.mem_.write32(outIdPtr, 1u);
        tb.retI16(0);
    });

    // ---- Mac OS 7.5.5 Threads Manager (ThreadsLib / Threads.h) ----
    struct ThreadHelper {
        static void yieldImpl(PPCToolbox& tb, uint32_t suggestedId) {
            if (tb.criticalDepth_ > 0) { tb.retI16(0); return; }
            size_t pickIdx = tb.threads_.size();
            for (size_t i = 0; i < tb.threads_.size(); ++i) {
                const auto& th = tb.threads_[i];
                if (!th.isMain && th.state == 0u && th.entryTvec != 0u) {
                    if (suggestedId == 0u || th.id == suggestedId) { pickIdx = i; break; }
                    if (pickIdx == tb.threads_.size()) pickIdx = i;
                }
            }
            if (pickIdx < tb.threads_.size()) {
                uint32_t prevId   = tb.currentThreadId_;
                uint32_t thId     = tb.threads_[pickIdx].id;
                uint32_t entryTv  = tb.threads_[pickIdx].entryTvec;
                uint32_t thParam  = tb.threads_[pickIdx].param;
                tb.threads_[pickIdx].state = 2u; // kRunningThreadState
                tb.currentThreadId_ = thId;
                uint32_t args[1] = {thParam};
                uint32_t res = tb.cpu_.callTVector(entryTv, args, 1u, 1000000u);
                tb.currentThreadId_ = prevId;
                for (auto& th : tb.threads_) {
                    if (th.id == thId) { th.result = res; th.state = 1u; break; }
                }
            }
            tb.retI16(0);
        }
    };
    reg("NewThread", [](PPCToolbox& tb) {
        // NewThread(threadStyle, threadEntry, threadParam, stackSize, options, threadResult, threadMade)
        uint32_t entryUpp  = tb.argU32(1);
        uint32_t param     = tb.argU32(2);
        uint32_t stackSz   = tb.argU32(3);
        uint32_t options   = tb.argU32(4);
        uint32_t outIdPtr  = tb.argU32(6);
        uint32_t id = tb.nextThreadId_++;
        PPCThread th;
        th.id        = id;
        uint32_t tvec = tb.resolveUPPToTVector(entryUpp);
        if (!tvec && entryUpp != 0u && tb.mem_.read16(entryUpp) != 0xAAFEu) {
            uint32_t code = tb.mem_.read32(entryUpp);
            if (code >= 0x100u && (code & 3u) == 0u) tvec = entryUpp;
        }
        th.entryTvec = tvec;
        th.param     = param;
        th.state     = (options & 1u) ? 1u : 0u; // kNewSuspend -> kStoppedThreadState(1), else kReadyThreadState(0)
        th.stackSize = stackSz ? stackSz : 32768u;
        th.isMain    = false;
        tb.threads_.push_back(th);
        if (outIdPtr) tb.mem_.write32(outIdPtr, id);
        tb.retI16(0);
    });
    reg("DisposeThread", [](PPCToolbox& tb) {
        uint32_t id = tb.argU32(0);
        for (auto it = tb.threads_.begin(); it != tb.threads_.end(); ++it) {
            if (it->id == id && !it->isMain) {
                tb.threads_.erase(it);
                tb.retI16(0);
                return;
            }
        }
        tb.retI16(-618); // threadNotFoundErr
    });
    reg("YieldToAnyThread", [](PPCToolbox& tb) { ThreadHelper::yieldImpl(tb, 0u); });
    reg("YieldToThread",    [](PPCToolbox& tb) { ThreadHelper::yieldImpl(tb, tb.argU32(0)); });
    reg("GetCurrentThread", [](PPCToolbox& tb) {
        if (tb.argU32(0)) tb.mem_.write32(tb.argU32(0), tb.currentThreadId_);
        tb.retI16(0);
    });
    reg("SetThreadState", [](PPCToolbox& tb) {
        uint32_t id = tb.argU32(0);
        uint16_t st = tb.argU16(1);
        for (auto& th : tb.threads_) {
            if (th.id == id) { th.state = st; tb.retI16(0); return; }
        }
        tb.retI16(-618);
    });
    reg("GetThreadState", [](PPCToolbox& tb) {
        uint32_t id = tb.argU32(0);
        uint32_t outSt = tb.argU32(1);
        for (const auto& th : tb.threads_) {
            if (th.id == id) {
                if (outSt) tb.mem_.write16(outSt, th.state);
                tb.retI16(0);
                return;
            }
        }
        tb.retI16(-618);
    });
    reg("ThreadBeginCritical", [](PPCToolbox& tb) { ++tb.criticalDepth_; tb.retI16(0); });
    reg("ThreadEndCritical",   [](PPCToolbox& tb) { if (tb.criticalDepth_ > 0) --tb.criticalDepth_; tb.retI16(0); });

    // ---- QuickTime Movie Toolbox (QuickTimeLib / Movies.h) ----
    reg("EnterMovies", [](PPCToolbox& tb) { tb.moviesEntered_ = true; tb.moviesLastErr_ = 0; tb.retI16(0); });
    reg("ExitMovies",  [](PPCToolbox& tb) { tb.moviesEntered_ = false; tb.movies_.clear(); });
    reg("NewMovie",    [](PPCToolbox& tb) {
        uint32_t p = tb.mem_.newPtr(64u, true);
        if (!p) { tb.moviesLastErr_ = -108; tb.moviesStickyErr_ = -108; tb.retU32(0u); return; }
        PPCMovie m; m.ptr = p;
        tb.movies_[p] = m;
        tb.moviesLastErr_ = 0;
        tb.retU32(p);
    });
    reg("DisposeMovie", [](PPCToolbox& tb) {
        uint32_t m = tb.argU32(0);
        if (m) { tb.movies_.erase(m); tb.mem_.disposePtr(m); }
        tb.moviesLastErr_ = 0;
    });
    reg("MoviesTask", [](PPCToolbox& tb) {
        uint32_t target = tb.argU32(0);
        for (auto& kv : tb.movies_) {
            if (target != 0u && kv.first != target) continue;
            if (kv.second.playing) {
                kv.second.curTime += 10;
                if (kv.second.curTime >= kv.second.duration) {
                    kv.second.curTime = kv.second.duration;
                    kv.second.playing = false;
                }
            }
        }
        tb.moviesLastErr_ = 0;
    });
    reg("GetMoviesError",       [](PPCToolbox& tb) { tb.retI16(tb.moviesLastErr_); });
    reg("GetMoviesStickyError", [](PPCToolbox& tb) { tb.retI16(tb.moviesStickyErr_); });
    reg("ClearMoviesStickyError",[](PPCToolbox& tb){ tb.moviesStickyErr_ = 0; });
    reg("StartMovie", [](PPCToolbox& tb) {
        auto it = tb.movies_.find(tb.argU32(0));
        if (it != tb.movies_.end()) it->second.playing = true;
        tb.moviesLastErr_ = 0;
    });
    reg("StopMovie", [](PPCToolbox& tb) {
        auto it = tb.movies_.find(tb.argU32(0));
        if (it != tb.movies_.end()) it->second.playing = false;
        tb.moviesLastErr_ = 0;
    });
    reg("IsMovieDone", [](PPCToolbox& tb) {
        auto it = tb.movies_.find(tb.argU32(0));
        bool done = (it == tb.movies_.end()) || (!it->second.playing && it->second.curTime >= it->second.duration);
        tb.retBool(done);
    });
    reg("GetMovieDuration", [](PPCToolbox& tb) {
        auto it = tb.movies_.find(tb.argU32(0));
        tb.retI32(it != tb.movies_.end() ? it->second.duration : 0);
    });
    reg("GetMovieTimeScale", [](PPCToolbox& tb) {
        auto it = tb.movies_.find(tb.argU32(0));
        tb.retI32(it != tb.movies_.end() ? it->second.timeScale : 600);
    });
    reg("GetMovieTimeValue", [](PPCToolbox& tb) {
        auto it = tb.movies_.find(tb.argU32(0));
        tb.retI32(it != tb.movies_.end() ? it->second.curTime : 0);
    });
    reg("SetMovieTimeValue", [](PPCToolbox& tb) {
        auto it = tb.movies_.find(tb.argU32(0));
        if (it != tb.movies_.end()) it->second.curTime = std::clamp(tb.argI32(1), 0, it->second.duration);
        tb.moviesLastErr_ = 0;
    });
    reg("GetMovieBox", [](PPCToolbox& tb) {
        auto it = tb.movies_.find(tb.argU32(0));
        if (tb.argU32(1)) tb.mem_.writeRect(tb.argU32(1), it != tb.movies_.end() ? it->second.box : MacRect{0, 0, 240, 320});
    });
    reg("SetMovieBox", [](PPCToolbox& tb) {
        auto it = tb.movies_.find(tb.argU32(0));
        if (it != tb.movies_.end() && tb.argU32(1)) it->second.box = tb.mem_.readRect(tb.argU32(1));
    });
    reg("SetMovieVolume", [](PPCToolbox& tb) {
        auto it = tb.movies_.find(tb.argU32(0));
        if (it != tb.movies_.end()) it->second.volume = tb.argI16(1);
    });
    reg("GetMovieVolume", [](PPCToolbox& tb) {
        auto it = tb.movies_.find(tb.argU32(0));
        tb.retI16(it != tb.movies_.end() ? it->second.volume : 256);
    });

    // ---- Balloon Help Manager (InterfaceLib / Balloons.h) ----
    reg("HMGetBalloons",   [](PPCToolbox& tb) { tb.retBool(tb.balloonsEnabled_); });
    reg("HMSetBalloons",   [](PPCToolbox& tb) {
        tb.balloonsEnabled_ = tb.argBool(0);
        if (!tb.balloonsEnabled_) tb.balloonShowing_ = false;
        tb.retI16(0);
    });
    reg("HMIsBalloon",     [](PPCToolbox& tb) { tb.retBool(tb.balloonShowing_); });
    reg("HMShowBalloon",   [](PPCToolbox& tb) { tb.balloonShowing_ = true;  tb.retI16(0); });
    reg("HMRemoveBalloon", [](PPCToolbox& tb) { tb.balloonShowing_ = false; tb.retI16(0); });

    // ---- Speech Manager (SpeechLib / SpeechSynthesis.h) ----
    reg("SpeechManagerVersion", [](PPCToolbox& tb) { tb.retU32(0x01048000u); }); // Speech Mgr 1.4
    reg("SpeakString", [](PPCToolbox& tb) {
        tb.lastSpokenText_ = tb.mem_.readPString(tb.argU32(0));
        tb.retI16(0);
    });
    reg("SpeechBusy", [](PPCToolbox& tb) { tb.retI16(0); });
    reg("NewSpeechChannel", [](PPCToolbox& tb) {
        uint32_t outPtr = tb.argU32(1);
        uint32_t ch = tb.mem_.newPtr(16u, true);
        if (!ch) { tb.retI16(-108); return; }
        tb.speechChannels_[ch] = true;
        if (outPtr) tb.mem_.write32(outPtr, ch);
        tb.retI16(0);
    });
    reg("DisposeSpeechChannel", [](PPCToolbox& tb) {
        uint32_t ch = tb.argU32(0);
        if (ch) { tb.speechChannels_.erase(ch); tb.mem_.disposePtr(ch); }
        tb.retI16(0);
    });
    reg("SpeakText", [](PPCToolbox& tb) {
        uint32_t buf = tb.argU32(1), len = std::min<uint32_t>(tb.argU32(2), 512u);
        if (buf && len > 0u) {
            tb.lastSpokenText_.assign(len, '\0');
            tb.mem_.readBytes(buf, &tb.lastSpokenText_[0], len);
        }
        tb.retI16(0);
    });
    reg("StopSpeech", [](PPCToolbox& tb) { tb.retI16(0); });
}

// =========================================================================
// 2. StdCLib / MSL_C / C++ Runtime
// =========================================================================
void PPCToolbox::registerStdCLibHandlers() {
    auto reg = [&](const char* name, HandlerFn fn) { handlerTable_[name] = fn; };

    // Memory allocation & ops
    reg("malloc", [](PPCToolbox& tb) {
        uint32_t sz = tb.argU32(0);
        uint32_t p = tb.mem_.newPtr(sz ? sz : 1u, false);
        if (p) tb.mallocSizes_[p] = sz;
        tb.retU32(p);
    });
    reg("calloc", [](PPCToolbox& tb) {
        uint32_t total = tb.argU32(0) * tb.argU32(1);
        uint32_t p = tb.mem_.newPtr(total ? total : 1u, true);
        if (p) tb.mallocSizes_[p] = total;
        tb.retU32(p);
    });
    reg("realloc", [](PPCToolbox& tb) {
        uint32_t oldP = tb.argU32(0), newSz = tb.argU32(1);
        if (!oldP) {
            uint32_t p = tb.mem_.newPtr(newSz ? newSz : 1u, false);
            if (p) tb.mallocSizes_[p] = newSz;
            tb.retU32(p);
            return;
        }
        if (newSz == 0u) {
            tb.mallocSizes_.erase(oldP);
            tb.mem_.disposePtr(oldP);
            tb.retU32(0u);
            return;
        }
        uint32_t oldSz = tb.mallocSizes_.count(oldP) ? tb.mallocSizes_[oldP] : tb.mem_.getPtrSize(oldP);
        uint32_t newP = tb.mem_.newPtr(newSz, false);
        if (!newP) { tb.retU32(0u); return; }
        uint32_t copyLen = std::min(oldSz, newSz);
        if (copyLen > 0u) tb.mem_.blockMove(oldP, newP, copyLen);
        tb.mallocSizes_.erase(oldP);
        tb.mem_.disposePtr(oldP);
        tb.mallocSizes_[newP] = newSz;
        tb.retU32(newP);
    });
    reg("free", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        if (p) { tb.mallocSizes_.erase(p); tb.mem_.disposePtr(p); }
    });
    reg("__nw__FUl",  handlerTable_["malloc"]);
    reg("__nwa__FUl", handlerTable_["malloc"]);
    reg("__dl__FPv",  handlerTable_["free"]);
    reg("__dla__FPv", handlerTable_["free"]);
    reg("memcpy", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0), src = tb.argU32(1), n = tb.argU32(2);
        if (n > 0u) tb.mem_.blockMove(src, dst, n);
        tb.retU32(dst);
    });
    reg("memmove", handlerTable_["memcpy"]);
    reg("bcopy", [](PPCToolbox& tb) {
        uint32_t src = tb.argU32(0), dst = tb.argU32(1), n = tb.argU32(2);
        if (n > 0u) tb.mem_.blockMove(src, dst, n);
    });
    reg("memset", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0);
        uint8_t  val = static_cast<uint8_t>(tb.argU32(1));
        uint32_t n   = tb.argU32(2);
        if (val == 0u) {
            tb.mem_.zeroBytes(dst, n);
        } else {
            uint32_t a = dst & 0x00FFFFFFu;
            if (a < RAM_SIZE && a + n <= RAM_SIZE) {
                std::memset(tb.mem_.rawRam() + a, val, n);
            } else {
                for (uint32_t i = 0; i < n; ++i) tb.mem_.write8(dst + i, val);
            }
        }
        tb.retU32(dst);
    });
    reg("bzero", [](PPCToolbox& tb) { tb.mem_.zeroBytes(tb.argU32(0), tb.argU32(1)); });
    reg("memcmp", [](PPCToolbox& tb) {
        uint32_t p1 = tb.argU32(0), p2 = tb.argU32(1), n = tb.argU32(2);
        for (uint32_t i = 0; i < n; ++i) {
            int d = static_cast<int>(tb.mem_.read8(p1 + i)) - static_cast<int>(tb.mem_.read8(p2 + i));
            if (d != 0) { tb.retI32(d); return; }
        }
        tb.retI32(0);
    });
    reg("bcmp", handlerTable_["memcmp"]);
    reg("memchr", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0); uint8_t c = static_cast<uint8_t>(tb.argU32(1)); uint32_t n = tb.argU32(2);
        for (uint32_t i = 0; i < n; ++i) {
            if (tb.mem_.read8(p + i) == c) { tb.retU32(p + i); return; }
        }
        tb.retU32(0u);
    });

    // Strings
    reg("strlen", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0), n = 0;
        if (p) { while (tb.mem_.read8(p + n) != 0u) ++n; }
        tb.retU32(n);
    });
    reg("strnlen", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0), maxN = tb.argU32(1), n = 0;
        if (p) { while (n < maxN && tb.mem_.read8(p + n) != 0u) ++n; }
        tb.retU32(n);
    });
    reg("strcpy", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0), src = tb.argU32(1), i = 0;
        while (true) {
            uint8_t c = tb.mem_.read8(src + i);
            tb.mem_.write8(dst + i, c);
            if (c == 0u) break;
            ++i;
        }
        tb.retU32(dst);
    });
    reg("strncpy", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0), src = tb.argU32(1), n = tb.argU32(2), i = 0;
        for (; i < n; ++i) {
            uint8_t c = tb.mem_.read8(src + i);
            tb.mem_.write8(dst + i, c);
            if (c == 0u) { ++i; break; }
        }
        for (; i < n; ++i) tb.mem_.write8(dst + i, 0u);
        tb.retU32(dst);
    });
    reg("strcat", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0), src = tb.argU32(1), d = 0, s = 0;
        while (tb.mem_.read8(dst + d) != 0u) ++d;
        while (true) {
            uint8_t c = tb.mem_.read8(src + s);
            tb.mem_.write8(dst + d + s, c);
            if (c == 0u) break;
            ++s;
        }
        tb.retU32(dst);
    });
    reg("strncat", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0), src = tb.argU32(1), n = tb.argU32(2), d = 0, s = 0;
        while (tb.mem_.read8(dst + d) != 0u) ++d;
        for (; s < n; ++s) {
            uint8_t c = tb.mem_.read8(src + s);
            if (c == 0u) break;
            tb.mem_.write8(dst + d + s, c);
        }
        tb.mem_.write8(dst + d + s, 0u);
        tb.retU32(dst);
    });
    reg("strcmp", [](PPCToolbox& tb) {
        uint32_t p1 = tb.argU32(0), p2 = tb.argU32(1), i = 0;
        while (true) {
            uint8_t c1 = tb.mem_.read8(p1 + i), c2 = tb.mem_.read8(p2 + i);
            if (c1 != c2 || c1 == 0u) { tb.retI32(static_cast<int>(c1) - static_cast<int>(c2)); return; }
            ++i;
        }
    });
    reg("strncmp", [](PPCToolbox& tb) {
        uint32_t p1 = tb.argU32(0), p2 = tb.argU32(1), n = tb.argU32(2);
        for (uint32_t i = 0; i < n; ++i) {
            uint8_t c1 = tb.mem_.read8(p1 + i), c2 = tb.mem_.read8(p2 + i);
            if (c1 != c2 || c1 == 0u) { tb.retI32(static_cast<int>(c1) - static_cast<int>(c2)); return; }
        }
        tb.retI32(0);
    });
    reg("strcasecmp", [](PPCToolbox& tb) {
        uint32_t p1 = tb.argU32(0), p2 = tb.argU32(1), i = 0;
        while (true) {
            int c1 = std::tolower(tb.mem_.read8(p1 + i)), c2 = std::tolower(tb.mem_.read8(p2 + i));
            if (c1 != c2 || c1 == 0) { tb.retI32(c1 - c2); return; }
            ++i;
        }
    });
    reg("strchr", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0); uint8_t target = static_cast<uint8_t>(tb.argU32(1));
        for (uint32_t i = 0; ; ++i) {
            uint8_t c = tb.mem_.read8(p + i);
            if (c == target) { tb.retU32(p + i); return; }
            if (c == 0u) { tb.retU32(0u); return; }
        }
    });
    reg("strrchr", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0), found = 0u; uint8_t target = static_cast<uint8_t>(tb.argU32(1));
        for (uint32_t i = 0; ; ++i) {
            uint8_t c = tb.mem_.read8(p + i);
            if (c == target) found = p + i;
            if (c == 0u) break;
        }
        tb.retU32(found);
    });
    reg("strstr", [](PPCToolbox& tb) {
        uint32_t h = tb.argU32(0), n = tb.argU32(1);
        std::string hs = tb.readCString(h), ns = tb.readCString(n);
        size_t pos = hs.find(ns);
        tb.retU32(pos == std::string::npos ? 0u : (h + static_cast<uint32_t>(pos)));
    });
    reg("strdup", [](PPCToolbox& tb) {
        std::string s = tb.readCString(tb.argU32(0));
        uint32_t p = tb.mem_.newPtr(static_cast<uint32_t>(s.size() + 1u), false);
        if (p) tb.writeCString(p, s);
        tb.retU32(p);
    });
    reg("p2cstr", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        std::string s = tb.mem_.readPString(p);
        tb.writeCString(p, s);
        tb.retU32(p);
    });
    reg("c2pstr", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        std::string s = tb.readCString(p, 255u);
        tb.mem_.writePString(p, s);
        tb.retU32(p);
    });
    reg("CopyPascalStringToC", [](PPCToolbox& tb) { tb.writeCString(tb.argU32(1), tb.mem_.readPString(tb.argU32(0))); });
    reg("CopyCStringToPascal", [](PPCToolbox& tb) { tb.mem_.writePString(tb.argU32(1), tb.readCString(tb.argU32(0), 255u)); });

    // Formatted I/O & string conversions
    reg("sprintf", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0);
        std::string fmt = tb.readCString(tb.argU32(1));
        char buf[4096];
        int n = tb.formatPrintf(buf, sizeof(buf), fmt, 2u, 0u, false);
        if (dst) tb.writeCString(dst, std::string(buf));
        tb.retI32(n);
    });
    reg("snprintf", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0), cap = tb.argU32(1);
        std::string fmt = tb.readCString(tb.argU32(2));
        char buf[4096];
        int n = tb.formatPrintf(buf, sizeof(buf), fmt, 3u, 0u, false);
        if (dst && cap > 0u) tb.writeCString(dst, std::string(buf), cap);
        tb.retI32(n);
    });
    reg("vsprintf", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0);
        std::string fmt = tb.readCString(tb.argU32(1));
        char buf[4096];
        int n = tb.formatPrintf(buf, sizeof(buf), fmt, 0u, tb.argU32(2), true);
        if (dst) tb.writeCString(dst, std::string(buf));
        tb.retI32(n);
    });
    reg("vsnprintf", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0), cap = tb.argU32(1);
        std::string fmt = tb.readCString(tb.argU32(2));
        char buf[4096];
        int n = tb.formatPrintf(buf, sizeof(buf), fmt, 0u, tb.argU32(3), true);
        if (dst && cap > 0u) tb.writeCString(dst, std::string(buf), cap);
        tb.retI32(n);
    });
    reg("printf", [](PPCToolbox& tb) {
        std::string fmt = tb.readCString(tb.argU32(0));
        char buf[4096];
        int n = tb.formatPrintf(buf, sizeof(buf), fmt, 1u, 0u, false);
        tb.stdoutBuf_ += buf;
        tb.retI32(n);
    });
    reg("fprintf", [](PPCToolbox& tb) {
        std::string fmt = tb.readCString(tb.argU32(1));
        char buf[4096];
        int n = tb.formatPrintf(buf, sizeof(buf), fmt, 2u, 0u, false);
        auto* f = tb.findStdioFile(tb.argU32(0));
        if (f && f->writable) {
            if (f->isMemory) {
                size_t len = std::strlen(buf);
                if (f->memPos + len > f->memBuf.size()) f->memBuf.resize(f->memPos + len);
                std::memcpy(f->memBuf.data() + f->memPos, buf, len);
                f->memPos += static_cast<uint32_t>(len);
            } else {
                uint32_t act = 0, np = 0;
                tb.vfs_.writeFork(f->vfsRefNum, reinterpret_cast<const uint8_t*>(buf),
                                  static_cast<uint32_t>(std::strlen(buf)), 0, 0, act, np);
            }
        } else {
            tb.stdoutBuf_ += buf;
        }
        tb.retI32(n);
    });
    reg("puts", [](PPCToolbox& tb) {
        tb.stdoutBuf_ += tb.readCString(tb.argU32(0));
        tb.stdoutBuf_.push_back('\n');
        tb.retI32(1);
    });
    reg("putchar", [](PPCToolbox& tb) {
        int c = static_cast<int>(tb.argU32(0) & 0xFFu);
        tb.stdoutBuf_.push_back(static_cast<char>(c));
        tb.retI32(c);
    });
    reg("sscanf", [](PPCToolbox& tb) {
        tb.retI32(tb.parseSscanf(tb.readCString(tb.argU32(0)), tb.readCString(tb.argU32(1)), 2u));
    });
    reg("atoi", [](PPCToolbox& tb) { tb.retI32(std::atoi(tb.readCString(tb.argU32(0)).c_str())); });
    reg("atol", [](PPCToolbox& tb) { tb.retI32(static_cast<int32_t>(std::atol(tb.readCString(tb.argU32(0)).c_str()))); });
    reg("atof", [](PPCToolbox& tb) { tb.retF64(std::atof(tb.readCString(tb.argU32(0)).c_str())); });
    reg("strtol", [](PPCToolbox& tb) {
        uint32_t strPtr = tb.argU32(0), endPtr = tb.argU32(1);
        int base = tb.argI32(2);
        std::string s = tb.readCString(strPtr);
        char* ep = nullptr;
        long v = std::strtol(s.c_str(), &ep, base);
        if (endPtr) tb.mem_.write32(endPtr, strPtr + static_cast<uint32_t>(ep - s.c_str()));
        tb.retI32(static_cast<int32_t>(v));
    });
    reg("strtoul", [](PPCToolbox& tb) {
        uint32_t strPtr = tb.argU32(0), endPtr = tb.argU32(1);
        int base = tb.argI32(2);
        std::string s = tb.readCString(strPtr);
        char* ep = nullptr;
        unsigned long v = std::strtoul(s.c_str(), &ep, base);
        if (endPtr) tb.mem_.write32(endPtr, strPtr + static_cast<uint32_t>(ep - s.c_str()));
        tb.retU32(static_cast<uint32_t>(v));
    });
    reg("strtod", [](PPCToolbox& tb) {
        uint32_t strPtr = tb.argU32(0), endPtr = tb.argU32(1);
        std::string s = tb.readCString(strPtr);
        char* ep = nullptr;
        double v = std::strtod(s.c_str(), &ep);
        if (endPtr) tb.mem_.write32(endPtr, strPtr + static_cast<uint32_t>(ep - s.c_str()));
        tb.retF64(v);
    });
    reg("strtof", [](PPCToolbox& tb) {
        uint32_t strPtr = tb.argU32(0), endPtr = tb.argU32(1);
        std::string s = tb.readCString(strPtr);
        char* ep = nullptr;
        float v = std::strtof(s.c_str(), &ep);
        if (endPtr) tb.mem_.write32(endPtr, strPtr + static_cast<uint32_t>(ep - s.c_str()));
        tb.retF32(v);
    });
    reg("strtoll", [](PPCToolbox& tb) {
        uint32_t strPtr = tb.argU32(0), endPtr = tb.argU32(1);
        int base = tb.argI32(2);
        std::string s = tb.readCString(strPtr);
        char* ep = nullptr;
        long long v = std::strtoll(s.c_str(), &ep, base);
        if (endPtr) tb.mem_.write32(endPtr, strPtr + static_cast<uint32_t>(ep - s.c_str()));
        tb.retI64(static_cast<int64_t>(v));
    });
    reg("strtoull", [](PPCToolbox& tb) {
        uint32_t strPtr = tb.argU32(0), endPtr = tb.argU32(1);
        int base = tb.argI32(2);
        std::string s = tb.readCString(strPtr);
        char* ep = nullptr;
        unsigned long long v = std::strtoull(s.c_str(), &ep, base);
        if (endPtr) tb.mem_.write32(endPtr, strPtr + static_cast<uint32_t>(ep - s.c_str()));
        tb.retU64(static_cast<uint64_t>(v));
    });
    reg("atoll", [](PPCToolbox& tb) {
        tb.retI64(static_cast<int64_t>(std::strtoll(tb.readCString(tb.argU32(0)).c_str(), nullptr, 10)));
    });

    // qsort & bsearch with REAL re-entrant PowerPC TVector callbacks!
    reg("qsort", [](PPCToolbox& tb) {
        uint32_t base = tb.argU32(0), nmemb = tb.argU32(1), size = tb.argU32(2), cmpTvec = tb.argU32(3);
        if (!base || nmemb <= 1u || size == 0u || !cmpTvec) return;
        // Sort index permutation using re-entrant PPC comparator, then permute elements cleanly
        std::vector<uint32_t> order(nmemb);
        for (uint32_t i = 0; i < nmemb; ++i) order[i] = i;
        std::stable_sort(order.begin(), order.end(), [&](uint32_t ia, uint32_t ib) {
            uint32_t args[2] = {base + ia * size, base + ib * size};
            int32_t c = static_cast<int32_t>(tb.cpu_.callTVector(cmpTvec, args, 2u));
            return c < 0;
        });
        std::vector<uint8_t> snap(static_cast<size_t>(nmemb) * size);
        tb.mem_.readBytes(base, snap.data(), static_cast<uint32_t>(snap.size()));
        std::vector<uint8_t> sorted(snap.size());
        for (uint32_t i = 0; i < nmemb; ++i) {
            std::memcpy(sorted.data() + static_cast<size_t>(i) * size,
                        snap.data()   + static_cast<size_t>(order[i]) * size, size);
        }
        tb.mem_.writeBytes(base, sorted.data(), static_cast<uint32_t>(sorted.size()));
    });
    reg("bsearch", [](PPCToolbox& tb) {
        uint32_t key = tb.argU32(0), base = tb.argU32(1), nmemb = tb.argU32(2), size = tb.argU32(3), cmpTvec = tb.argU32(4);
        if (!base || nmemb == 0u || size == 0u || !cmpTvec) { tb.retU32(0u); return; }
        uint32_t lo = 0, hi = nmemb;
        while (lo < hi) {
            uint32_t mid = lo + (hi - lo) / 2u;
            uint32_t elemAddr = base + mid * size;
            uint32_t args[2] = {key, elemAddr};
            int32_t c = static_cast<int32_t>(tb.cpu_.callTVector(cmpTvec, args, 2u));
            if (c == 0) { tb.retU32(elemAddr); return; }
            if (c < 0) hi = mid;
            else lo = mid + 1u;
        }
        tb.retU32(0u);
    });

    // Random, Time, Process, Ctype
    reg("abs",   [](PPCToolbox& tb) { int32_t v = tb.argI32(0); tb.retI32(v < 0 ? -v : v); });
    reg("labs",  handlerTable_["abs"]);
    reg("srand", [](PPCToolbox& tb) { tb.randSeed_ = tb.argU32(0); });
    reg("rand",  [](PPCToolbox& tb) {
        tb.randSeed_ = tb.randSeed_ * 1103515245u + 12345u;
        tb.retI32(static_cast<int32_t>((tb.randSeed_ >> 16) & 0x7FFFu));
    });
    reg("exit",  [](PPCToolbox& tb) {
        for (auto it = tb.atexitHandlers_.rbegin(); it != tb.atexitHandlers_.rend(); ++it) {
            tb.cpu_.callTVector(*it, nullptr, 0u);
        }
        tb.appRunning_ = false;
        tb.cpu_.halted = true;
        if (tb.onExitToShell) tb.onExitToShell();
    });
    reg("_exit", handlerTable_["exit"]);
    reg("abort", handlerTable_["exit"]);
    reg("atexit",[](PPCToolbox& tb) { tb.atexitHandlers_.push_back(tb.argU32(0)); tb.retI32(0); });
    reg("clock", [](PPCToolbox& tb) { tb.retU32(tb.ticks_); }); // Classic Mac CLOCKS_PER_SEC = 60
    reg("time",  [](PPCToolbox& tb) {
        uint32_t t = static_cast<uint32_t>(std::time(nullptr)) + 2082844800u;
        if (tb.argU32(0)) tb.mem_.write32(tb.argU32(0), t);
        tb.retU32(t);
    });
    reg("difftime", [](PPCToolbox& tb) {
        tb.retF64(static_cast<double>(tb.argU32(0)) - static_cast<double>(tb.argU32(1)));
    });

    // <time.h> calendar conversions. Classic Mac StdCLib time_t = unsigned seconds since 1904-01-01
    // (matches time() above); struct tm = 9 x 32-bit ints {sec,min,hour,mday,mon,year,wday,yday,isdst}.
    struct TmHelper {
        static int64_t macToUnix() { return 2082844800; } // 1904 -> 1970 epoch delta
        static void writeTm(PPCToolbox& tb, uint32_t p, const std::tm& t) {
            const int v[9] = {t.tm_sec, t.tm_min, t.tm_hour, t.tm_mday, t.tm_mon,
                              t.tm_year, t.tm_wday, t.tm_yday, t.tm_isdst};
            for (int i = 0; i < 9; ++i) tb.mem_.write32(p + static_cast<uint32_t>(i * 4), static_cast<uint32_t>(v[i]));
        }
        static std::tm readTm(PPCToolbox& tb, uint32_t p) {
            std::tm t{};
            if (!p) return t;
            auto rd = [&](int i) { return static_cast<int>(static_cast<int32_t>(tb.mem_.read32(p + static_cast<uint32_t>(i * 4)))); };
            t.tm_sec = rd(0); t.tm_min = rd(1); t.tm_hour = rd(2); t.tm_mday = rd(3); t.tm_mon = rd(4);
            t.tm_year = rd(5); t.tm_wday = rd(6); t.tm_yday = rd(7); t.tm_isdst = rd(8);
            return t;
        }
        static bool toTm(int64_t unixT, bool local, std::tm& out) {
            std::time_t tt = static_cast<std::time_t>(unixT);
#ifdef _WIN32
            return (local ? localtime_s(&out, &tt) : gmtime_s(&out, &tt)) == 0;
#else
            return (local ? localtime_r(&tt, &out) : gmtime_r(&tt, &out)) != nullptr;
#endif
        }
        static uint32_t staticTm(PPCToolbox& tb) {
            if (!tb.stdcTmPtr_) tb.stdcTmPtr_ = tb.mem_.newPtr(48u, true);
            return tb.stdcTmPtr_;
        }
        static uint32_t ascBuf(PPCToolbox& tb) {
            if (!tb.stdcAscBufPtr_) tb.stdcAscBufPtr_ = tb.mem_.newPtr(32u, true);
            return tb.stdcAscBufPtr_;
        }
        static std::string asctimeStr(const std::tm& t) {
            static const char* const kDays[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
            static const char* const kMons[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                                  "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
            char b[48];
            std::snprintf(b, sizeof(b), "%s %s %2d %02d:%02d:%02d %d\n",
                          kDays[((t.tm_wday % 7) + 7) % 7], kMons[((t.tm_mon % 12) + 12) % 12],
                          t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, t.tm_year + 1900);
            return b;
        }
        static void convert(PPCToolbox& tb, bool local) {
            uint32_t tp = tb.argU32(0);
            if (!tp) { tb.retU32(0u); return; }
            std::tm t{};
            if (!toTm(static_cast<int64_t>(tb.mem_.read32(tp)) - macToUnix(), local, t)) { tb.retU32(0u); return; }
            uint32_t p = staticTm(tb);
            writeTm(tb, p, t);
            tb.retU32(p);
        }
    };
    reg("gmtime",    [](PPCToolbox& tb) { TmHelper::convert(tb, false); });
    reg("localtime", [](PPCToolbox& tb) { TmHelper::convert(tb, true); });
    reg("mktime", [](PPCToolbox& tb) {
        uint32_t p = tb.argU32(0);
        if (!p) { tb.retU32(0xFFFFFFFFu); return; }
        std::tm t = TmHelper::readTm(tb, p);
        t.tm_isdst = -1;
        std::time_t r = std::mktime(&t);
        if (r == static_cast<std::time_t>(-1)) { tb.retU32(0xFFFFFFFFu); return; }
        TmHelper::writeTm(tb, p, t); // normalized fields + wday/yday, like ANSI mktime
        tb.retU32(static_cast<uint32_t>(static_cast<int64_t>(r) + TmHelper::macToUnix()));
    });
    reg("strftime", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0), maxSz = tb.argU32(1);
        std::string fmt = tb.readCString(tb.argU32(2), 512u);
        std::tm t = TmHelper::readTm(tb, tb.argU32(3));
        char buf[1024];
        size_t cap = std::min<size_t>(sizeof(buf), maxSz);
        size_t n = (cap > 0u) ? std::strftime(buf, cap, fmt.c_str(), &t) : 0u;
        if (dst && maxSz > 0u) tb.writeCString(dst, std::string(buf, n), maxSz);
        tb.retU32(static_cast<uint32_t>(n));
    });
    reg("asctime", [](PPCToolbox& tb) {
        uint32_t p = TmHelper::ascBuf(tb);
        tb.writeCString(p, TmHelper::asctimeStr(TmHelper::readTm(tb, tb.argU32(0))), 32u);
        tb.retU32(p);
    });
    reg("ctime", [](PPCToolbox& tb) {
        uint32_t tp = tb.argU32(0);
        std::tm t{};
        if (!tp || !TmHelper::toTm(static_cast<int64_t>(tb.mem_.read32(tp)) - TmHelper::macToUnix(), true, t)) {
            tb.retU32(0u);
            return;
        }
        uint32_t p = TmHelper::ascBuf(tb);
        tb.writeCString(p, TmHelper::asctimeStr(t), 32u);
        tb.retU32(p);
    });
    reg("getenv",   [](PPCToolbox& tb) { tb.retU32(0u); });
    reg("isalpha",  [](PPCToolbox& tb) { tb.retI32(std::isalpha(tb.argI32(0) & 0xFF) ? 1 : 0); });
    reg("isdigit",  [](PPCToolbox& tb) { tb.retI32(std::isdigit(tb.argI32(0) & 0xFF) ? 1 : 0); });
    reg("isalnum",  [](PPCToolbox& tb) { tb.retI32(std::isalnum(tb.argI32(0) & 0xFF) ? 1 : 0); });
    reg("isspace",  [](PPCToolbox& tb) { tb.retI32(std::isspace(tb.argI32(0) & 0xFF) ? 1 : 0); });
    reg("isupper",  [](PPCToolbox& tb) { tb.retI32(std::isupper(tb.argI32(0) & 0xFF) ? 1 : 0); });
    reg("islower",  [](PPCToolbox& tb) { tb.retI32(std::islower(tb.argI32(0) & 0xFF) ? 1 : 0); });
    reg("isxdigit", [](PPCToolbox& tb) { tb.retI32(std::isxdigit(tb.argI32(0) & 0xFF) ? 1 : 0); });
    reg("isprint",  [](PPCToolbox& tb) { tb.retI32(std::isprint(tb.argI32(0) & 0xFF) ? 1 : 0); });
    reg("toupper",  [](PPCToolbox& tb) { tb.retI32(std::toupper(tb.argI32(0) & 0xFF)); });
    reg("tolower",  [](PPCToolbox& tb) { tb.retI32(std::tolower(tb.argI32(0) & 0xFF)); });

    // Stdio File I/O (backed by MacVFS!)
    reg("fopen", [](PPCToolbox& tb) {
        std::string path = tb.readCString(tb.argU32(0));
        std::string mode = tb.readCString(tb.argU32(1));
        bool wantWrite  = (mode.find('w') != std::string::npos || mode.find('a') != std::string::npos || mode.find('+') != std::string::npos);
        bool wantTrunc  = (mode.find('w') != std::string::npos);
        bool wantAppend = (mode.find('a') != std::string::npos);
        bool wantRead   = (mode.find('r') != std::string::npos || mode.find('+') != std::string::npos);

        if (wantWrite) {
            if (!tb.vfs_.resolveNode(tb.vfs_.curVolRefNum(), tb.vfs_.curDirID(), path)) {
                tb.vfs_.createFile(tb.vfs_.curVolRefNum(), tb.vfs_.curDirID(), path, fourCC("TEXT"), fourCC("ttxt"));
            }
        }
        int16_t refNum = 0;
        int16_t err = tb.vfs_.openFork(tb.vfs_.curVolRefNum(), tb.vfs_.curDirID(), path, false, wantWrite ? 3 : 1, refNum);
        if (err != 0) { tb.retU32(0u); return; }
        if (wantTrunc) tb.vfs_.setEOF(refNum, 0u);
        if (wantAppend) { uint32_t np = 0; tb.vfs_.setFPos(refNum, 2, 0, np); }

        StdioFile f;
        f.vfsRefNum = refNum;
        f.readable = wantRead;
        f.writable = wantWrite;
        tb.retU32(tb.allocStdioFile(std::move(f)));
    });
    reg("tmpfile", [](PPCToolbox& tb) {
        StdioFile f; f.isMemory = true; f.readable = true; f.writable = true;
        tb.retU32(tb.allocStdioFile(std::move(f)));
    });
    reg("fclose", [](PPCToolbox& tb) {
        uint32_t ptr = tb.argU32(0);
        auto* f = tb.findStdioFile(ptr);
        if (!f) { tb.retI32(-1); return; }
        if (!f->isMemory) tb.vfs_.closeFork(f->vfsRefNum);
        tb.stdioFiles_.erase(ptr);
        tb.mem_.disposePtr(ptr);
        tb.retI32(0);
    });
    reg("fread", [](PPCToolbox& tb) {
        uint32_t dst = tb.argU32(0), elemSz = tb.argU32(1), count = tb.argU32(2), fp = tb.argU32(3);
        auto* f = tb.findStdioFile(fp);
        if (!f || elemSz == 0u || count == 0u) { tb.retU32(0u); return; }
        uint32_t req = elemSz * count;
        if (f->isMemory) {
            uint32_t avail = (f->memPos < f->memBuf.size()) ? static_cast<uint32_t>(f->memBuf.size() - f->memPos) : 0u;
            uint32_t act = std::min(req, avail);
            if (act > 0u) tb.mem_.writeBytes(dst, f->memBuf.data() + f->memPos, act);
            f->memPos += act;
            if (act < req) f->eof = true;
            tb.retU32(act / elemSz);
            return;
        }
        std::vector<uint8_t> tmp(req);
        uint32_t act = 0, np = 0;
        int16_t err = tb.vfs_.readFork(f->vfsRefNum, tmp.data(), req, 0, 0, act, np);
        if (act > 0u) tb.mem_.writeBytes(dst, tmp.data(), act);
        if (err == MacVFS::eofErr || act < req) f->eof = true;
        tb.retU32(act / elemSz);
    });
    reg("fwrite", [](PPCToolbox& tb) {
        uint32_t src = tb.argU32(0), elemSz = tb.argU32(1), count = tb.argU32(2), fp = tb.argU32(3);
        auto* f = tb.findStdioFile(fp);
        if (!f || elemSz == 0u || count == 0u) { tb.retU32(0u); return; }
        uint32_t req = elemSz * count;
        std::vector<uint8_t> tmp(req);
        tb.mem_.readBytes(src, tmp.data(), req);
        if (f->isMemory) {
            if (f->memPos + req > f->memBuf.size()) f->memBuf.resize(f->memPos + req);
            std::memcpy(f->memBuf.data() + f->memPos, tmp.data(), req);
            f->memPos += req;
            tb.retU32(count);
            return;
        }
        uint32_t act = 0, np = 0;
        tb.vfs_.writeFork(f->vfsRefNum, tmp.data(), req, 0, 0, act, np);
        tb.retU32(act / elemSz);
    });
    reg("fseek", [](PPCToolbox& tb) {
        auto* f = tb.findStdioFile(tb.argU32(0));
        int32_t off = tb.argI32(1); int whence = tb.argI32(2);
        if (!f) { tb.retI32(-1); return; }
        f->eof = false; f->ungetChar = -1;
        if (f->isMemory) {
            int64_t base = (whence == 0) ? 0 : (whence == 1 ? int64_t(f->memPos) : int64_t(f->memBuf.size()));
            f->memPos = static_cast<uint32_t>(std::max<int64_t>(0, base + off));
            tb.retI32(0);
            return;
        }
        uint16_t mode = (whence == 0) ? 1u : (whence == 2 ? 2u : 3u); // fsFromStart/LEOF/Mark
        uint32_t np = 0;
        tb.retI32(tb.vfs_.setFPos(f->vfsRefNum, mode, off, np) == 0 ? 0 : -1);
    });
    reg("ftell", [](PPCToolbox& tb) {
        auto* f = tb.findStdioFile(tb.argU32(0));
        if (!f) { tb.retI32(-1); return; }
        if (f->isMemory) { tb.retI32(static_cast<int32_t>(f->memPos)); return; }
        uint32_t pos = 0;
        tb.vfs_.getFPos(f->vfsRefNum, pos);
        tb.retI32(static_cast<int32_t>(pos));
    });
    reg("rewind", [](PPCToolbox& tb) {
        auto* f = tb.findStdioFile(tb.argU32(0));
        if (!f) return;
        f->eof = false; f->err = false; f->ungetChar = -1;
        if (f->isMemory) f->memPos = 0;
        else { uint32_t np = 0; tb.vfs_.setFPos(f->vfsRefNum, 1, 0, np); }
    });
    reg("feof",     [](PPCToolbox& tb) { auto* f = tb.findStdioFile(tb.argU32(0)); tb.retI32((f && f->eof) ? 1 : 0); });
    reg("ferror",   [](PPCToolbox& tb) { auto* f = tb.findStdioFile(tb.argU32(0)); tb.retI32((f && f->err) ? 1 : 0); });
    reg("clearerr", [](PPCToolbox& tb) { if (auto* f = tb.findStdioFile(tb.argU32(0))) { f->eof = false; f->err = false; } });
    reg("fflush",   [](PPCToolbox& tb) { tb.retI32(0); });
}

// =========================================================================
// 3. MathLib (IEEE-754 double & float + Apple fp.h)
// =========================================================================
void PPCToolbox::registerMathLibHandlers() {
    auto reg = [&](const char* name, HandlerFn fn) { handlerTable_[name] = fn; };

    reg("sin",   [](PPCToolbox& tb) { tb.retF64(std::sin(tb.argF64(0))); });
    reg("cos",   [](PPCToolbox& tb) { tb.retF64(std::cos(tb.argF64(0))); });
    reg("tan",   [](PPCToolbox& tb) { tb.retF64(std::tan(tb.argF64(0))); });
    reg("asin",  [](PPCToolbox& tb) { tb.retF64(std::asin(tb.argF64(0))); });
    reg("acos",  [](PPCToolbox& tb) { tb.retF64(std::acos(tb.argF64(0))); });
    reg("atan",  [](PPCToolbox& tb) { tb.retF64(std::atan(tb.argF64(0))); });
    reg("atan2", [](PPCToolbox& tb) { tb.retF64(std::atan2(tb.argF64(0), tb.argF64(1))); });
    reg("sinh",  [](PPCToolbox& tb) { tb.retF64(std::sinh(tb.argF64(0))); });
    reg("cosh",  [](PPCToolbox& tb) { tb.retF64(std::cosh(tb.argF64(0))); });
    reg("tanh",  [](PPCToolbox& tb) { tb.retF64(std::tanh(tb.argF64(0))); });
    reg("asinh", [](PPCToolbox& tb) { tb.retF64(std::asinh(tb.argF64(0))); });
    reg("acosh", [](PPCToolbox& tb) { tb.retF64(std::acosh(tb.argF64(0))); });
    reg("atanh", [](PPCToolbox& tb) { tb.retF64(std::atanh(tb.argF64(0))); });
    reg("exp2",  [](PPCToolbox& tb) { tb.retF64(std::exp2(tb.argF64(0))); });
    reg("sqrt",  [](PPCToolbox& tb) { tb.retF64(std::sqrt(tb.argF64(0))); });
    reg("cbrt",  [](PPCToolbox& tb) { tb.retF64(std::cbrt(tb.argF64(0))); });
    reg("pow",   [](PPCToolbox& tb) { tb.retF64(std::pow(tb.argF64(0), tb.argF64(1))); });
    reg("exp",   [](PPCToolbox& tb) { tb.retF64(std::exp(tb.argF64(0))); });
    reg("expm1", [](PPCToolbox& tb) { tb.retF64(std::expm1(tb.argF64(0))); });
    reg("log",   [](PPCToolbox& tb) { tb.retF64(std::log(tb.argF64(0))); });
    reg("log1p", [](PPCToolbox& tb) { tb.retF64(std::log1p(tb.argF64(0))); });
    reg("log10", [](PPCToolbox& tb) { tb.retF64(std::log10(tb.argF64(0))); });
    reg("log2",  [](PPCToolbox& tb) { tb.retF64(std::log2(tb.argF64(0))); });
    reg("floor", [](PPCToolbox& tb) { tb.retF64(std::floor(tb.argF64(0))); });
    reg("ceil",  [](PPCToolbox& tb) { tb.retF64(std::ceil(tb.argF64(0))); });
    reg("trunc", [](PPCToolbox& tb) { tb.retF64(std::trunc(tb.argF64(0))); });
    reg("round", [](PPCToolbox& tb) { tb.retF64(std::round(tb.argF64(0))); });
    reg("rint",  [](PPCToolbox& tb) { tb.retF64(std::rint(tb.argF64(0))); });
    reg("nearbyint", [](PPCToolbox& tb) { tb.retF64(std::nearbyint(tb.argF64(0))); });
    reg("rinttol",   [](PPCToolbox& tb) { tb.retI32(static_cast<int32_t>(std::lrint(tb.argF64(0)))); });
    reg("roundtol",  [](PPCToolbox& tb) { tb.retI32(static_cast<int32_t>(std::lround(tb.argF64(0)))); });
    reg("fabs",      [](PPCToolbox& tb) { tb.retF64(std::fabs(tb.argF64(0))); });
    reg("fmod",      [](PPCToolbox& tb) { tb.retF64(std::fmod(tb.argF64(0), tb.argF64(1))); });
    reg("remainder", [](PPCToolbox& tb) { tb.retF64(std::remainder(tb.argF64(0), tb.argF64(1))); });
    reg("copysign",  [](PPCToolbox& tb) { tb.retF64(std::copysign(tb.argF64(0), tb.argF64(1))); });
    reg("hypot",     [](PPCToolbox& tb) { tb.retF64(std::hypot(tb.argF64(0), tb.argF64(1))); });
    reg("fmin",      [](PPCToolbox& tb) { tb.retF64(std::fmin(tb.argF64(0), tb.argF64(1))); });
    reg("fmax",      [](PPCToolbox& tb) { tb.retF64(std::fmax(tb.argF64(0), tb.argF64(1))); });
    reg("fdim",      [](PPCToolbox& tb) { tb.retF64(std::fdim(tb.argF64(0), tb.argF64(1))); });
    reg("fma",       [](PPCToolbox& tb) { tb.retF64(std::fma(tb.argF64(0), tb.argF64(1), tb.argF64(2))); });
    reg("nextafter", [](PPCToolbox& tb) { tb.retF64(std::nextafter(tb.argF64(0), tb.argF64(1))); });
    reg("ldexp", [](PPCToolbox& tb) {
        // double ldexp(double x, int exp): x in f1 (consumes GPR slots 0..1), exp in r5 (slot 2)!
        // Note: if caller is simple test putting exp in r3, check both: in PPC CFM ABI, double takes 2 GPR slots, so int arg is in r5!
        tb.retF64(std::ldexp(tb.argF64(0), tb.argI32(2)));
    });
    reg("scalbn", handlerTable_["ldexp"]);
    reg("frexp", [](PPCToolbox& tb) {
        // double frexp(double x, int* exp): x in f1 (slots 0..1), expPtr in r5 (slot 2)
        int exp = 0;
        double m = std::frexp(tb.argF64(0), &exp);
        uint32_t expPtr = tb.argU32(2);
        if (expPtr) tb.mem_.write32(expPtr, static_cast<uint32_t>(exp));
        tb.retF64(m);
    });
    reg("modf", [](PPCToolbox& tb) {
        // double modf(double x, double* iptr): x in f1 (slots 0..1), iptr in r5 (slot 2)
        double ipart = 0.0;
        double frac = std::modf(tb.argF64(0), &ipart);
        uint32_t iptr = tb.argU32(2);
        if (iptr) {
            uint64_t b; std::memcpy(&b, &ipart, 8);
            tb.mem_.write32(iptr, static_cast<uint32_t>(b >> 32));
            tb.mem_.write32(iptr + 4u, static_cast<uint32_t>(b & 0xFFFFFFFFu));
        }
        tb.retF64(frac);
    });
    reg("isnan",    [](PPCToolbox& tb) { tb.retI32(std::isnan(tb.argF64(0)) ? 1 : 0); });
    reg("__isnand", handlerTable_["isnan"]);
    reg("isinf",    [](PPCToolbox& tb) { tb.retI32(std::isinf(tb.argF64(0)) ? 1 : 0); });
    reg("isfinite", [](PPCToolbox& tb) { tb.retI32(std::isfinite(tb.argF64(0)) ? 1 : 0); });
    reg("__isfinited", handlerTable_["isfinite"]);
    reg("signbit",  [](PPCToolbox& tb) { tb.retI32(std::signbit(tb.argF64(0)) ? 1 : 0); });
    reg("ilogb",    [](PPCToolbox& tb) { tb.retI32(std::ilogb(tb.argF64(0))); });
    reg("logb",     [](PPCToolbox& tb) { tb.retF64(std::logb(tb.argF64(0))); });

    // Float single-precision MathLib variants
    reg("sinf",   [](PPCToolbox& tb) { tb.retF32(std::sin(tb.argF32(0))); });
    reg("cosf",   [](PPCToolbox& tb) { tb.retF32(std::cos(tb.argF32(0))); });
    reg("tanf",   [](PPCToolbox& tb) { tb.retF32(std::tan(tb.argF32(0))); });
    reg("asinf",  [](PPCToolbox& tb) { tb.retF32(std::asin(tb.argF32(0))); });
    reg("acosf",  [](PPCToolbox& tb) { tb.retF32(std::acos(tb.argF32(0))); });
    reg("atanf",  [](PPCToolbox& tb) { tb.retF32(std::atan(tb.argF32(0))); });
    reg("atan2f", [](PPCToolbox& tb) { tb.retF32(std::atan2(tb.argF32(0), tb.argF32(1))); });
    reg("sqrtf",  [](PPCToolbox& tb) { tb.retF32(std::sqrt(tb.argF32(0))); });
    reg("powf",   [](PPCToolbox& tb) { tb.retF32(std::pow(tb.argF32(0), tb.argF32(1))); });
    reg("expf",   [](PPCToolbox& tb) { tb.retF32(std::exp(tb.argF32(0))); });
    reg("logf",   [](PPCToolbox& tb) { tb.retF32(std::log(tb.argF32(0))); });
    reg("log10f", [](PPCToolbox& tb) { tb.retF32(std::log10(tb.argF32(0))); });
    reg("floorf",    [](PPCToolbox& tb) { tb.retF32(std::floor(tb.argF32(0))); });
    reg("ceilf",     [](PPCToolbox& tb) { tb.retF32(std::ceil(tb.argF32(0))); });
    reg("truncf",    [](PPCToolbox& tb) { tb.retF32(std::trunc(tb.argF32(0))); });
    reg("roundf",    [](PPCToolbox& tb) { tb.retF32(std::round(tb.argF32(0))); });
    reg("fmodf",     [](PPCToolbox& tb) { tb.retF32(std::fmod(tb.argF32(0), tb.argF32(1))); });
    reg("hypotf",    [](PPCToolbox& tb) { tb.retF32(std::hypot(tb.argF32(0), tb.argF32(1))); });
    reg("cbrtf",     [](PPCToolbox& tb) { tb.retF32(std::cbrt(tb.argF32(0))); });
    reg("sinhf",     [](PPCToolbox& tb) { tb.retF32(std::sinh(tb.argF32(0))); });
    reg("coshf",     [](PPCToolbox& tb) { tb.retF32(std::cosh(tb.argF32(0))); });
    reg("tanhf",     [](PPCToolbox& tb) { tb.retF32(std::tanh(tb.argF32(0))); });
    reg("copysignf", [](PPCToolbox& tb) { tb.retF32(std::copysign(tb.argF32(0), tb.argF32(1))); });
    reg("fabsf",  [](PPCToolbox& tb) { tb.retF32(std::fabs(tb.argF32(0))); });
    reg("fmodf",  [](PPCToolbox& tb) { tb.retF32(std::fmod(tb.argF32(0), tb.argF32(1))); });

    // Apple fp.h / SANE bridges
    reg("x80tod", [](PPCToolbox& tb) {
        uint8_t b[10]; tb.mem_.readBytes(tb.argU32(0), b, 10);
        tb.retF64(decodeExt80BE(b));
    });
    reg("x80told", [](PPCToolbox& tb) {
        // void x80told(const extended80* x80, long double* ld) -> 16-byte PPC double-double {val, 0.0}
        uint8_t b[10]; tb.mem_.readBytes(tb.argU32(0), b, 10);
        double d = decodeExt80BE(b);
        uint32_t outPtr = tb.argU32(1);
        if (outPtr) {
            uint64_t bits; std::memcpy(&bits, &d, 8);
            tb.mem_.write32(outPtr + 0u, static_cast<uint32_t>(bits >> 32));
            tb.mem_.write32(outPtr + 4u, static_cast<uint32_t>(bits & 0xFFFFFFFFu));
            tb.mem_.write32(outPtr + 8u, 0u);
            tb.mem_.write32(outPtr + 12u, 0u);
        }
    });
    reg("num2dec", [](PPCToolbox& tb) {
        // void num2dec(const decform* f [r3], double x [f1 / slots 1..2], decimal* d [r6 / slot 3])
        uint32_t fPtr = tb.argU32(0);
        double x = tb.argF64(0);
        uint32_t dPtr = tb.argU32(3);
        if (!dPtr) return;
        uint8_t style = fPtr ? tb.mem_.read8(fPtr) : 0u;
        int16_t digits = fPtr ? static_cast<int16_t>(tb.mem_.read16(fPtr + 2u)) : 6;
        if (digits < 1) digits = 1;
        if (digits > 17) digits = 17;

        tb.mem_.zeroBytes(dPtr, 42u);
        bool neg = std::signbit(x);
        tb.mem_.write8(dPtr + 0u, neg ? 1u : 0u);
        double ax = std::fabs(x);
        std::string sig;
        int16_t exp10 = 0;
        if (std::isnan(ax)) {
            sig = "N";
        } else if (std::isinf(ax)) {
            sig = "I";
        } else if (ax == 0.0) {
            sig = "0";
            exp10 = 0;
        } else {
            char buf[64];
            if (style == 1u) { // FIXEDDECIMAL
                std::snprintf(buf, sizeof(buf), "%.*f", digits, ax);
                std::string s(buf);
                size_t dot = s.find('.');
                if (dot != std::string::npos) {
                    exp10 = static_cast<int16_t>(-(static_cast<int>(s.size() - dot - 1)));
                    s.erase(dot, 1);
                }
                while (s.size() > 1u && s[0] == '0') s.erase(0, 1);
                sig = s;
            } else { // FLOATDECIMAL
                std::snprintf(buf, sizeof(buf), "%.*e", digits - 1, ax);
                std::string s(buf);
                size_t epos = s.find('e');
                int e = (epos != std::string::npos) ? std::atoi(s.c_str() + epos + 1) : 0;
                std::string m = (epos != std::string::npos) ? s.substr(0, epos) : s;
                size_t dot = m.find('.');
                if (dot != std::string::npos) m.erase(dot, 1);
                sig = m;
                exp10 = static_cast<int16_t>(e - static_cast<int>(sig.size()) + 1);
            }
        }
        tb.mem_.write16(dPtr + 2u, static_cast<uint16_t>(exp10));
        tb.mem_.writePString(dPtr + 4u, sig, 36);
    });
    reg("dec2str", [](PPCToolbox& tb) {
        // void dec2str(const decform* f [r3], const decimal* d [r4], char* s [r5])
        uint32_t fPtr = tb.argU32(0), dPtr = tb.argU32(1), sPtr = tb.argU32(2);
        if (!dPtr || !sPtr) return;
        uint8_t style = fPtr ? tb.mem_.read8(fPtr) : 0u;
        int16_t digits = fPtr ? static_cast<int16_t>(tb.mem_.read16(fPtr + 2u)) : 6;
        uint8_t sgn = tb.mem_.read8(dPtr + 0u);
        int16_t exp10 = static_cast<int16_t>(tb.mem_.read16(dPtr + 2u));
        std::string sig = tb.mem_.readPString(dPtr + 4u);
        std::string out;
        if (sgn) out.push_back('-');
        if (sig == "N") out += "NAN";
        else if (sig == "I") out += "INF";
        else if (sig.empty() || sig == "0") {
            if (style == 1u && digits > 0) { out += "0."; out.append(static_cast<size_t>(digits), '0'); }
            else out += "0";
        } else if (style == 1u) {
            int intDigits = static_cast<int>(sig.size()) + exp10;
            if (intDigits <= 0) {
                out += "0.";
                out.append(static_cast<size_t>(-intDigits), '0');
                out += sig;
            } else if (intDigits >= static_cast<int>(sig.size())) {
                out += sig;
                out.append(static_cast<size_t>(intDigits - static_cast<int>(sig.size())), '0');
                if (digits > 0) { out.push_back('.'); out.append(static_cast<size_t>(digits), '0'); }
            } else {
                out += sig.substr(0, static_cast<size_t>(intDigits));
                out.push_back('.');
                out += sig.substr(static_cast<size_t>(intDigits));
            }
        } else {
            out.push_back(sig[0]);
            if (sig.size() > 1u) { out.push_back('.'); out += sig.substr(1); }
            int e = exp10 + static_cast<int>(sig.size()) - 1;
            char eb[16]; std::snprintf(eb, sizeof(eb), "e%+03d", e);
            out += eb;
        }
        tb.writeCString(sPtr, out, 80u);
    });
    reg("dtox80", [](PPCToolbox& tb) {
        // void dtox80(const double* x, extended80* x80)
        uint32_t dPtr = tb.argU32(0), xPtr = tb.argU32(1);
        uint64_t bits = (uint64_t(tb.mem_.read32(dPtr)) << 32) | tb.mem_.read32(dPtr + 4u);
        double d; std::memcpy(&d, &bits, 8);
        uint8_t b[10]; encodeExt80BE(d, b);
        tb.mem_.writeBytes(xPtr, b, 10);
    });
    reg("compound", [](PPCToolbox& tb) { tb.retF64(std::pow(1.0 + tb.argF64(0), tb.argF64(1))); });
    reg("annuity",  [](PPCToolbox& tb) {
        double r = tb.argF64(0), n = tb.argF64(1);
        tb.retF64(r == 0.0 ? n : (1.0 - std::pow(1.0 + r, -n)) / r);
    });
}

// =========================================================================
// 4. Mixed Mode Manager (UPPs & Universal Proc Invocation)
// =========================================================================
// =========================================================================
// FixMath (Fixed 16.16 / Fract 2.30 / 64-bit Wide) -- InterfaceLib & MathLib exports backed by the
// shared fixmath:: module (Toolbox rounding: half away from zero; saturation to 0x7FFFFFFF/0x80000000)
// =========================================================================
void PPCToolbox::registerFixMathHandlers() {
    auto reg = [&](const char* name, HandlerFn fn) { handlerTable_[name] = fn; };
    struct WideIO {
        static fixmath::Wide read(PPCToolbox& tb, uint32_t p) {
            fixmath::Wide w;
            if (p) { w.hi = static_cast<int32_t>(tb.mem_.read32(p)); w.lo = tb.mem_.read32(p + 4u); }
            return w;
        }
        static void write(PPCToolbox& tb, uint32_t p, const fixmath::Wide& w) {
            if (p) { tb.mem_.write32(p, static_cast<uint32_t>(w.hi)); tb.mem_.write32(p + 4u, w.lo); }
        }
    };
    reg("FixMul",   [](PPCToolbox& tb) { tb.retI32(fixmath::fixMul(tb.argI32(0), tb.argI32(1))); });
    reg("FixDiv",   [](PPCToolbox& tb) { tb.retI32(fixmath::fixDiv(tb.argI32(0), tb.argI32(1))); });
    reg("FixRatio", [](PPCToolbox& tb) { tb.retI32(fixmath::fixRatio(tb.argI16(0), tb.argI16(1))); });
    reg("FixRound", [](PPCToolbox& tb) { tb.retI16(fixmath::fixRound(tb.argI32(0))); });
    reg("Long2Fix", [](PPCToolbox& tb) { tb.retI32(fixmath::long2Fix(tb.argI32(0))); });
    reg("Fix2Long", [](PPCToolbox& tb) { tb.retI32(fixmath::fix2Long(tb.argI32(0))); });
    reg("Fix2Frac", [](PPCToolbox& tb) { tb.retI32(fixmath::fix2Frac(tb.argI32(0))); });
    reg("Frac2Fix", [](PPCToolbox& tb) { tb.retI32(fixmath::frac2Fix(tb.argI32(0))); });
    reg("FracMul",  [](PPCToolbox& tb) { tb.retI32(fixmath::fracMul(tb.argI32(0), tb.argI32(1))); });
    reg("FracDiv",  [](PPCToolbox& tb) { tb.retI32(fixmath::fracDiv(tb.argI32(0), tb.argI32(1))); });
    reg("FracSqrt", [](PPCToolbox& tb) { tb.retI32(fixmath::fracSqrt(tb.argI32(0))); });
    reg("FracSin",  [](PPCToolbox& tb) { tb.retI32(fixmath::fracSin(tb.argI32(0))); });
    reg("FracCos",  [](PPCToolbox& tb) { tb.retI32(fixmath::fracCos(tb.argI32(0))); });
    reg("FixATan2", [](PPCToolbox& tb) { tb.retI32(fixmath::fixATan2(tb.argI32(0), tb.argI32(1))); });
    // Fixed/Fract <-> double (PowerPC fp.h style: double in f1)
    reg("Fix2X",  [](PPCToolbox& tb) { tb.retF64(static_cast<double>(fixmath::fix2X(tb.argI32(0)))); });
    reg("Frac2X", [](PPCToolbox& tb) { tb.retF64(static_cast<double>(fixmath::frac2X(tb.argI32(0)))); });
    reg("X2Fix",  [](PPCToolbox& tb) { tb.retI32(fixmath::x2Fix(static_cast<long double>(tb.argF64(0)))); });
    reg("X2Frac", [](PPCToolbox& tb) { tb.retI32(fixmath::x2Frac(static_cast<long double>(tb.argF64(0)))); });
    // 64-bit wide math (Math64 / FixMath.h): wide* = {SInt32 hi; UInt32 lo}
    reg("WideAdd", [](PPCToolbox& tb) {
        uint32_t t = tb.argU32(0);
        fixmath::Wide w = WideIO::read(tb, t);
        fixmath::wideAdd(w, WideIO::read(tb, tb.argU32(1)));
        WideIO::write(tb, t, w);
        tb.retU32(t);
    });
    reg("WideSubtract", [](PPCToolbox& tb) {
        uint32_t t = tb.argU32(0);
        fixmath::Wide w = WideIO::read(tb, t);
        fixmath::wideSubtract(w, WideIO::read(tb, tb.argU32(1)));
        WideIO::write(tb, t, w);
        tb.retU32(t);
    });
    reg("WideNegate", [](PPCToolbox& tb) {
        uint32_t t = tb.argU32(0);
        fixmath::Wide w = WideIO::read(tb, t);
        fixmath::wideNegate(w);
        WideIO::write(tb, t, w);
        tb.retU32(t);
    });
    reg("WideCompare", [](PPCToolbox& tb) {
        tb.retI16(fixmath::wideCompare(WideIO::read(tb, tb.argU32(0)), WideIO::read(tb, tb.argU32(1))));
    });
    reg("WideMultiply", [](PPCToolbox& tb) {
        uint32_t t = tb.argU32(2);
        WideIO::write(tb, t, fixmath::wideMultiply(tb.argI32(0), tb.argI32(1)));
        tb.retU32(t);
    });
    reg("WideDivide", [](PPCToolbox& tb) {
        int32_t rem = 0;
        int32_t q = fixmath::wideDivide(WideIO::read(tb, tb.argU32(0)), tb.argI32(1), &rem);
        if (uint32_t rp = tb.argU32(2)) tb.mem_.write32(rp, static_cast<uint32_t>(rem));
        tb.retI32(q);
    });
    reg("WideWideDivide", [](PPCToolbox& tb) {
        uint32_t t = tb.argU32(0);
        int32_t rem = 0;
        fixmath::Wide q = fixmath::wideWideDivide(WideIO::read(tb, t), tb.argI32(1), &rem);
        WideIO::write(tb, t, q);
        if (uint32_t rp = tb.argU32(2)) tb.mem_.write32(rp, static_cast<uint32_t>(rem));
        tb.retU32(t);
    });
    reg("WideShift", [](PPCToolbox& tb) {
        uint32_t t = tb.argU32(0);
        fixmath::Wide w = WideIO::read(tb, t);
        fixmath::wideShift(w, tb.argI32(1));
        WideIO::write(tb, t, w);
        tb.retU32(t);
    });
    reg("WideBitShift", [](PPCToolbox& tb) {
        uint32_t t = tb.argU32(0);
        fixmath::Wide w = WideIO::read(tb, t);
        fixmath::wideBitShift(w, tb.argI32(1));
        WideIO::write(tb, t, w);
        tb.retU32(t);
    });
    reg("WideSquareRoot", [](PPCToolbox& tb) {
        tb.retU32(fixmath::wideSquareRoot(WideIO::read(tb, tb.argU32(0))));
    });
}

void PPCToolbox::registerMixedModeHandlers() {
    auto reg = [&](const char* name, HandlerFn fn) { handlerTable_[name] = fn; };

    reg("NewRoutineDescriptor", [](PPCToolbox& tb) {
        tb.retU32(tb.createRoutineDescriptor(tb.argU32(0), tb.argU32(1), static_cast<uint8_t>(tb.argU32(2))));
    });
    reg("NewFatRoutineDescriptor", [](PPCToolbox& tb) {
        // NewFatRoutineDescriptor(m68kProc, ppcProc, procInfo, isa)
        tb.retU32(tb.createFatRoutineDescriptor(tb.argU32(0), tb.argU32(1), tb.argU32(2)));
    });
    reg("DisposeRoutineDescriptor", [](PPCToolbox& tb) {
        uint32_t rd = tb.argU32(0);
        if (rd && tb.mem_.read16(rd) == 0xAAFEu) tb.mem_.disposePtr(rd);
    });
    reg("CallUniversalProc", [](PPCToolbox& tb) {
        uint32_t upp = tb.argU32(0);
        uint32_t procInfo = tb.argU32(1);
        // Forward args starting at slot 2 (r5..r10 + stack slots 8..9)
        uint32_t fwdArgs[8];
        for (uint32_t i = 0; i < 8u; ++i) fwdArgs[i] = tb.argU32(2u + i);

        uint32_t tvec = tb.resolveUPPToTVector(upp);
        if (tvec) {
            tb.retU32(tb.cpu_.callTVector(tvec, fwdArgs, 8u));
            return;
        }
        // Fallback: Mixed Mode PPC -> 68k callback bridge (e.g. Wolfenstein 3D's 68k MDRV #11 synth!)
        uint32_t proc68k = 0u, effProcInfo = procInfo;
        if (tb.m68kCallBridge_ && tb.resolveUPPToM68k(upp, procInfo, proc68k, effProcInfo)) {
            tb.retU32(tb.m68kCallBridge_(proc68k, effProcInfo, fwdArgs, 8));
            return;
        }
        tb.retU32(0u);
    });
    reg("CallOSTrapUniversalProc", handlerTable_["CallUniversalProc"]);

    // Typed UPP convenience wrappers (Classic Mac / Carbon headers)
    auto makeUPP = [](PPCToolbox& tb) {
        tb.retU32(tb.createRoutineDescriptor(tb.argU32(0), 0u, 1u));
    };
    auto disposeUPP = [](PPCToolbox& tb) {
        uint32_t rd = tb.argU32(0);
        if (rd && tb.mem_.read16(rd) == 0xAAFEu) tb.mem_.disposePtr(rd);
    };
    const char* uppTypes[] = {
        "ModalFilter", "UserItem", "ControlAction", "AEEventHandler",
        "SndCallBack", "GrowZone", "DragGrayRgn", "MenuDef", "WindowDef",
        "ThreadEntry", "ThreadSwitch", "ThreadTermination",
        "ControlDef", "Timer", "QDText", "QDRect", "QDBits", "ListSearch",
        "FileFilter", "DlgHook"
    };
    for (const char* t : uppTypes) {
        handlerTable_[std::string("New") + t + "UPP"]     = makeUPP;
        handlerTable_[std::string("Dispose") + t + "UPP"] = disposeUPP;
    }
    reg("InvokeModalFilterUPP", [](PPCToolbox& tb) {
        uint32_t tvec = tb.resolveUPPToTVector(tb.argU32(3));
        uint32_t a[3] = {tb.argU32(0), tb.argU32(1), tb.argU32(2)};
        tb.retU32(tvec ? tb.cpu_.callTVector(tvec, a, 3u) : 0u);
    });
    reg("InvokeUserItemUPP", [](PPCToolbox& tb) {
        uint32_t tvec = tb.resolveUPPToTVector(tb.argU32(2));
        uint32_t a[2] = {tb.argU32(0), tb.argU32(1)};
        if (tvec) tb.cpu_.callTVector(tvec, a, 2u);
    });
    reg("InvokeControlActionUPP", [](PPCToolbox& tb) {
        uint32_t tvec = tb.resolveUPPToTVector(tb.argU32(2));
        uint32_t a[2] = {tb.argU32(0), tb.argU32(1)};
        if (tvec) tb.cpu_.callTVector(tvec, a, 2u);
    });
}

// =========================================================================
// Built-in Native 32-bit Big-Endian PowerPC PEF/CFM MacWeb (PPC) Browser!
// =========================================================================
namespace {

inline void pushPEFBE16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
}

inline void pushPEFBE32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
}

// Minimal 32-bit Big-Endian PowerPC Assembler with symbolic forward/backward branches
struct PPCAsm {
    std::vector<uint32_t> code;
    std::unordered_map<std::string, size_t> labels;
    struct Fixup { size_t idx; std::string target; bool isCond; uint32_t bo; uint32_t bi; };
    std::vector<Fixup> fixups;

    void emit(uint32_t w) { code.push_back(w); }
    void label(const std::string& name) { labels[name] = code.size(); }

    void addi(uint32_t d, uint32_t a, int16_t simm)  { emit((14u << 26) | (d << 21) | (a << 16) | (static_cast<uint16_t>(simm))); }
    void addis(uint32_t d, uint32_t a, int16_t simm) { emit((15u << 26) | (d << 21) | (a << 16) | (static_cast<uint16_t>(simm))); }
    void li(uint32_t d, int16_t v)                   { addi(d, 0, v); }
    void lis(uint32_t d, int16_t v)                  { addis(d, 0, v); }
    void ori(uint32_t a, uint32_t s, uint16_t uimm)  { emit((24u << 26) | (s << 21) | (a << 16) | uimm); }
    void xoris(uint32_t a, uint32_t s, uint16_t u)   { emit((27u << 26) | (s << 21) | (a << 16) | u); }
    void andi_(uint32_t a, uint32_t s, uint16_t m)   { emit((28u << 26) | (s << 21) | (a << 16) | m); }
    void mulli(uint32_t d, uint32_t a, int16_t imm)  { emit((7u  << 26) | (d << 21) | (a << 16) | static_cast<uint16_t>(imm)); }
    void mr(uint32_t a, uint32_t s)                  { emit((31u << 26) | (s << 21) | (a << 16) | (s << 11) | (444u << 1)); }
    void add(uint32_t d, uint32_t a, uint32_t b)     { emit((31u << 26) | (d << 21) | (a << 16) | (b << 11) | (266u << 1)); }
    void subf(uint32_t d, uint32_t a, uint32_t b)    { emit((31u << 26) | (d << 21) | (a << 16) | (b << 11) | (40u << 1)); }
    void neg(uint32_t d, uint32_t a)                 { emit((8u  << 26) | (d << 21) | (a << 16)); } // subfic d, a, 0
    void divw(uint32_t d, uint32_t a, uint32_t b)    { emit((31u << 26) | (d << 21) | (a << 16) | (b << 11) | (491u << 1)); }
    void slwi(uint32_t a, uint32_t s, uint32_t n)    { emit((21u << 26) | (s << 21) | (a << 16) | (n << 11) | (0u << 6) | ((31u - n) << 1)); }
    void srwi(uint32_t a, uint32_t s, uint32_t n)    { emit((21u << 26) | (s << 21) | (a << 16) | ((32u - n) << 11) | (n << 6) | (31u << 1)); }
    void srwi16(uint32_t a, uint32_t s)              { emit((21u << 26) | (s << 21) | (a << 16) | (16u << 11) | (16u << 6) | (31u << 1)); }
    void lwz(uint32_t d, int16_t off, uint32_t a)    { emit((32u << 26) | (d << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void lwzx(uint32_t d, uint32_t a, uint32_t b)    { emit((31u << 26) | (d << 21) | (a << 16) | (b << 11) | (23u << 1)); }
    void lbz(uint32_t d, int16_t off, uint32_t a)    { emit((34u << 26) | (d << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void lhz(uint32_t d, int16_t off, uint32_t a)    { emit((40u << 26) | (d << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void lha(uint32_t d, int16_t off, uint32_t a)    { emit((42u << 26) | (d << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void stw(uint32_t s, int16_t off, uint32_t a)    { emit((36u << 26) | (s << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void stwu(uint32_t s, int16_t off, uint32_t a)   { emit((37u << 26) | (s << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void sth(uint32_t s, int16_t off, uint32_t a)    { emit((44u << 26) | (s << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void stb(uint32_t s, int16_t off, uint32_t a)    { emit((38u << 26) | (s << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void stbx(uint32_t s, uint32_t a, uint32_t b)    { emit((31u << 26) | (s << 21) | (a << 16) | (b << 11) | (215u << 1)); }
    void lfd(uint32_t d, int16_t off, uint32_t a)    { emit((50u << 26) | (d << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void stfd(uint32_t s, int16_t off, uint32_t a)   { emit((54u << 26) | (s << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void fadd(uint32_t d, uint32_t a, uint32_t b)    { emit((63u << 26) | (d << 21) | (a << 16) | (b << 11) | (21u << 1)); }
    void fsub(uint32_t d, uint32_t a, uint32_t b)    { emit((63u << 26) | (d << 21) | (a << 16) | (b << 11) | (20u << 1)); }
    void fmul(uint32_t d, uint32_t a, uint32_t c)    { emit((63u << 26) | (d << 21) | (a << 16) | (c << 6)  | (25u << 1)); }
    void fdiv(uint32_t d, uint32_t a, uint32_t b)    { emit((63u << 26) | (d << 21) | (a << 16) | (b << 11) | (18u << 1)); }
    void fmadd(uint32_t d, uint32_t a, uint32_t c, uint32_t b) { emit((63u << 26) | (d << 21) | (a << 16) | (b << 11) | (c << 6) | (29u << 1)); }
    void fmsub(uint32_t d, uint32_t a, uint32_t c, uint32_t b)  { emit((63u << 26) | (d << 21) | (a << 16) | (b << 11) | (c << 6) | (28u << 1)); }
    void fnmsub(uint32_t d, uint32_t a, uint32_t c, uint32_t b) { emit((63u << 26) | (d << 21) | (a << 16) | (b << 11) | (c << 6) | (30u << 1)); }
    void fsel(uint32_t d, uint32_t a, uint32_t c, uint32_t b)   { emit((63u << 26) | (d << 21) | (a << 16) | (b << 11) | (c << 6) | (23u << 1)); }
    void fsqrt(uint32_t d, uint32_t b)               { emit((63u << 26) | (d << 21) | (b << 11) | (22u << 1)); }
    void fsqrts(uint32_t d, uint32_t b)              { emit((59u << 26) | (d << 21) | (b << 11) | (22u << 1)); }
    void fmr(uint32_t d, uint32_t b)                 { emit((63u << 26) | (d << 21) | (b << 11) | (72u << 1)); }
    void fneg(uint32_t d, uint32_t b)                { emit((63u << 26) | (d << 21) | (b << 11) | (40u << 1)); }
    void fctiwz(uint32_t d, uint32_t b)              { emit((63u << 26) | (d << 21) | (b << 11) | (15u << 1)); }
    void fcmpu(uint32_t crfD, uint32_t a, uint32_t b){ emit((63u << 26) | (crfD << 23) | (a << 16) | (b << 11) | (0u << 1)); }
    void cmpwi(uint32_t a, int16_t simm)             { emit((11u << 26) | (a << 16) | static_cast<uint16_t>(simm)); }
    void cmpw(uint32_t a, uint32_t b)                { emit((31u << 26) | (a << 16) | (b << 11)); }
    void mflr(uint32_t d)                            { emit((31u << 26) | (d << 21) | (8u << 16) | (339u << 1)); }
    void mtctr(uint32_t s)                           { emit((31u << 26) | (s << 21) | (9u << 16) | (467u << 1)); }
    void bctrl()                                     { emit(0x4E800421u); }
    void blr()                                       { emit(0x4E800020u); }

    void b(const std::string& t)    { fixups.push_back({code.size(), t, false, 0, 0}); emit(0x60000000u); }
    void beq(const std::string& t)  { fixups.push_back({code.size(), t, true, 12, 2}); emit(0x60000000u); }
    void bne(const std::string& t)  { fixups.push_back({code.size(), t, true,  4, 2}); emit(0x60000000u); }
    void blt(const std::string& t)  { fixups.push_back({code.size(), t, true, 12, 0}); emit(0x60000000u); }
    void bge(const std::string& t)  { fixups.push_back({code.size(), t, true,  4, 0}); emit(0x60000000u); }
    void bgt(const std::string& t)  { fixups.push_back({code.size(), t, true, 12, 1}); emit(0x60000000u); }
    void ble(const std::string& t)  { fixups.push_back({code.size(), t, true,  4, 1}); emit(0x60000000u); }
    void bdnz(const std::string& t) { fixups.push_back({code.size(), t, true, 16, 0}); emit(0x60000000u); }
    // Local subroutine call (bl label) -- LK bit patched in resolve()
    std::vector<size_t> linkFixups;
    void bl(const std::string& t)   { linkFixups.push_back(code.size()); b(t); }

    // Genuine Apple CFM TVector call through RTOC (r2) slot offset
    void callTVector(int16_t tocOff) {
        lwz(12, tocOff, 2);
        lwz(0, 0, 12);
        mtctr(0);
        stw(2, 20, 1);
        lwz(2, 4, 12);
        bctrl();
        lwz(2, 20, 1);
    }

    bool resolve() {
        for (const auto& f : fixups) {
            auto it = labels.find(f.target);
            if (it == labels.end()) return false;
            int32_t delta = (static_cast<int32_t>(it->second) - static_cast<int32_t>(f.idx)) * 4;
            if (!f.isCond) {
                code[f.idx] = (18u << 26) | (static_cast<uint32_t>(delta) & 0x03FFFFFCu);
            } else {
                code[f.idx] = (16u << 26) | (f.bo << 21) | (f.bi << 16) | (static_cast<uint32_t>(delta) & 0xFFFCu);
            }
        }
        for (size_t idx : linkFixups) code[idx] |= 1u; // bl (LK = 1)
        return true;
    }
};

} // namespace

bool buildMacWebPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    // 1. Declare all InterfaceLib CFM imports (TOC slots start at RTOC + 8)
    struct Imp { const char* name; uint8_t cls; };
    const std::vector<Imp> imps = {
        {"InitGraf",       kPEFTVectorSymbol}, // 0
        {"InitFonts",      kPEFTVectorSymbol}, // 1
        {"InitWindows",    kPEFTVectorSymbol}, // 2
        {"InitMenus",      kPEFTVectorSymbol}, // 3
        {"InitCursor",     kPEFTVectorSymbol}, // 4
        {"NewMenu",        kPEFTVectorSymbol}, // 5
        {"AppendMenu",     kPEFTVectorSymbol}, // 6
        {"InsertMenu",     kPEFTVectorSymbol}, // 7
        {"DrawMenuBar",    kPEFTVectorSymbol}, // 8
        {"MenuSelect",     kPEFTVectorSymbol}, // 9
        {"MenuKey",        kPEFTVectorSymbol}, // 10
        {"HiliteMenu",     kPEFTVectorSymbol}, // 11
        {"NewCWindow",     kPEFTVectorSymbol}, // 12
        {"SetPort",        kPEFTVectorSymbol}, // 13
        {"SetRect",        kPEFTVectorSymbol}, // 14
        {"EraseRect",      kPEFTVectorSymbol}, // 15
        {"FrameRect",      kPEFTVectorSymbol}, // 16
        {"FrameRoundRect", kPEFTVectorSymbol}, // 17
        {"MoveTo",         kPEFTVectorSymbol}, // 18
        {"LineTo",         kPEFTVectorSymbol}, // 19
        {"TextFont",       kPEFTVectorSymbol}, // 20
        {"TextSize",       kPEFTVectorSymbol}, // 21
        {"DrawString",     kPEFTVectorSymbol}, // 22
        {"DrawGrowIcon",   kPEFTVectorSymbol}, // 23
        {"WaitNextEvent",  kPEFTVectorSymbol}, // 24
        {"BeginUpdate",    kPEFTVectorSymbol}, // 25
        {"EndUpdate",      kPEFTVectorSymbol}, // 26
        {"FindWindow",     kPEFTVectorSymbol}, // 27
        {"GlobalToLocal",  kPEFTVectorSymbol}, // 28
        {"DragWindow",     kPEFTVectorSymbol}, // 29
        {"GrowWindow",     kPEFTVectorSymbol}, // 30
        {"SizeWindow",     kPEFTVectorSymbol}, // 31
        {"TrackGoAway",    kPEFTVectorSymbol}, // 32
        {"TrackBox",       kPEFTVectorSymbol}, // 33
        {"ZoomWindow",     kPEFTVectorSymbol}, // 34
        {"ExitToShell",    kPEFTVectorSymbol}, // 35
        {"WebNav",         kPEFTVectorSymbol}, // 36
        {"WebRender",      kPEFTVectorSymbol}, // 37
        {"WebClick",       kPEFTVectorSymbol}, // 38
        {"WebKey",         kPEFTVectorSymbol}, // 39
        {"WebPoll",        kPEFTVectorSymbol}, // 40
        {"WebScroll",      kPEFTVectorSymbol}, // 41
        {"WebBack",        kPEFTVectorSymbol}, // 42
        {"WebFwd",         kPEFTVectorSymbol}, // 43
        {"WebReload",      kPEFTVectorSymbol}, // 44
        {"WebHome",        kPEFTVectorSymbol}, // 45
        {"WebToggleJS",    kPEFTVectorSymbol}, // 46
        {"WebGetUrlP",     kPEFTVectorSymbol}, // 47
        {"WebGetStatusP",  kPEFTVectorSymbol}, // 48
        {"WebCopy",        kPEFTVectorSymbol}, // 49
        {"WebSelectAll",     kPEFTVectorSymbol}, // 50
        {"WebSetUrlFocus",   kPEFTVectorSymbol}, // 51
        {"StringWidth",      kPEFTVectorSymbol}, // 52
        {"RGBForeColor",     kPEFTVectorSymbol}, // 53
        {"TickCount",        kPEFTVectorSymbol}, // 54
        {"PenSize",          kPEFTVectorSymbol}, // 55
        {"PaintRect",        kPEFTVectorSymbol}, // 56
        {"WebGetClipboardP", kPEFTVectorSymbol}, // 57
        {"WebSetClipboardP", kPEFTVectorSymbol}, // 58
        {"WebToggleReader",  kPEFTVectorSymbol}, // 59
        {"WebIsReaderMode",  kPEFTVectorSymbol}, // 60
        {"WebGetUrl",        kPEFTVectorSymbol}, // 61
        {"WebGetTitleP",     kPEFTVectorSymbol}, // 62
        {"WebGetScrollY",    kPEFTVectorSymbol}, // 63
        {"WebSetScrollY",    kPEFTVectorSymbol}, // 64
        {"PaintRoundRect",   kPEFTVectorSymbol}, // 65
        {"BlockMoveData",    kPEFTVectorSymbol}, // 66
        {"qd",               kPEFDataSymbol},    // 67
        {"WebBuildViewSource", kPEFTVectorSymbol}, // 68
        {"WebBuildPageInfo",   kPEFTVectorSymbol}, // 69
        {"WebFindInPage",      kPEFTVectorSymbol}, // 70
        {"WebFindNext",        kPEFTVectorSymbol}, // 71
        {"WebFindPrev",        kPEFTVectorSymbol}, // 72
        {"WebFindClear",       kPEFTVectorSymbol}, // 73
        {"WebFindStatusP",     kPEFTVectorSymbol}, // 74
        {"WebAddBookmark",     kPEFTVectorSymbol}, // 75
        {"WebBookmarkCount",   kPEFTVectorSymbol}, // 76
        {"WebBookmarkTitleP",  kPEFTVectorSymbol}, // 77
        {"WebNavBookmark",     kPEFTVectorSymbol}, // 78
        {"WebShowBookmarks",   kPEFTVectorSymbol}, // 79
        {"WebSetPrefersDarkMode", kPEFTVectorSymbol}, // 80
        {"WebPrefersDarkMode",    kPEFTVectorSymbol}, // 81
        {"CheckItem",             kPEFTVectorSymbol}, // 82
        {"WebSetLoadImages",      kPEFTVectorSymbol}, // 83
        {"WebLoadImages",         kPEFTVectorSymbol}, // 84
        {"WebBuildStorageInspector", kPEFTVectorSymbol}, // 85
        {"WebCursorAt",              kPEFTVectorSymbol}, // 86
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    // 2. Build Data Section (RTOC = section 1 base)
    //   [0..7]:     Main TVector {code=0, toc=0}
    //   [8..327]:   80 import slots (80 * 4 = 320 B)
    //   [352..367]: EventRecord (16 B)
    //   [368..375]: scratch Rect (8 B)
    //   [376..379]: scratch Point (4 B)
    //   [380..383]: hitWin ptr (4 B)
    //   [384..391]: bBox Rect (8 B)
    //   [396..651]: urlBuf (256 B Pascal string)
    //   [656..911]: statusBuf (256 B Pascal string)
    //   [912..967]: RGB16 color constants
    //   [968..975]: tabCount (4 B), activeTab (4 B)
    //   [976..2895]: 6 Tab Slots * 320 B each (urlC[256] + titleP[48] + scrollY[4] + readerOn[4] + pad[8])
    //   [2896..3087]: Find bar (open flag, query, status) + Bookmarks menu handle & title scratch
    //   [3088..]:   Constant Pascal & C strings
    constexpr int16_t kEvtOff         = 416;
    constexpr int16_t kRectOff        = 432;
    constexpr int16_t kPtOff          = 440;
    constexpr int16_t kHitWinOff      = 444;
    constexpr int16_t kBBoxOff        = 448;
    constexpr int16_t kUrlBufOff      = 460;
    constexpr int16_t kStBufOff       = 720;
    constexpr int16_t kRgbBlueOff     = 976;
    constexpr int16_t kRgbSelBgOff    = 984;
    constexpr int16_t kRgbBlackOff    = 992;
    constexpr int16_t kRgbWhiteOff    = 1000;
    constexpr int16_t kRgbTabBgOff    = 1008;
    constexpr int16_t kRgbTabInactOff = 1016;
    constexpr int16_t kRgbReaderOnOff = 1024;
    constexpr int16_t kTabCountOff    = 1032;
    constexpr int16_t kActiveTabOff   = 1036;
    constexpr int16_t kTabSlotsOff    = 1040;
    constexpr int16_t kTabStride      = 320;
    constexpr int16_t kMaxTabs        = 6;
    constexpr int16_t kVpTopY         = 65;
    constexpr int16_t kFindOpenOff    = 2960; // 4 B: inline Find bar visible
    constexpr int16_t kBkMenuOff      = 2964; // 4 B: Bookmarks MenuHandle
    constexpr int16_t kFindQueryOff   = 2968; // 64 B Pascal string (max 60 chars + NUL)
    constexpr int16_t kFindStatusOff  = 3032; // 48 B Pascal string ("3 of 12" / "Not found")
    constexpr int16_t kBkTitleOff     = 3080; // 64 B Pascal scratch for bookmark menu titles
    constexpr int16_t kRgbFindBgOff   = 3144; // 8 B Find bar platinum backdrop
    constexpr int16_t kGoMenuOff      = 3152; // 4 B Go MenuHandle (Prefer Dark Mode checkmark)
    constexpr int16_t kGoDarkItem     = 13;   // Go -> Prefer Dark Mode
    constexpr int16_t kGoImgItem      = 14;   // Go -> Load Images (Cmd+Shift+I)
    constexpr int16_t kGoStorageItem  = 15;   // Go -> Cookies & Storage... (about:storage)
    constexpr int16_t kFindH          = 22;   // Find bar height (sits between viewport and status bar)
    static_assert(8 + 87 * 4 <= kEvtOff, "import slots overlap EventRecord");
    static_assert(kTabSlotsOff + kMaxTabs * kTabStride <= kFindOpenOff, "tab slots overlap find state");

    std::vector<uint8_t> data(3160, 0);
    auto setRGBData = [&](int16_t off, uint8_t r, uint8_t g, uint8_t b) {
        data[static_cast<size_t>(off + 0)] = r; data[static_cast<size_t>(off + 1)] = r;
        data[static_cast<size_t>(off + 2)] = g; data[static_cast<size_t>(off + 3)] = g;
        data[static_cast<size_t>(off + 4)] = b; data[static_cast<size_t>(off + 5)] = b;
    };
    setRGBData(kRgbBlueOff,     0x00u, 0x66u, 0xFFu); // Focus ring blue
    setRGBData(kRgbSelBgOff,    0xB0u, 0xD2u, 0xFFu); // Mac OS 7.5.5 selection blue
    setRGBData(kRgbBlackOff,    0x00u, 0x00u, 0x00u);
    setRGBData(kRgbWhiteOff,    0xFFu, 0xFFu, 0xFFu);
    setRGBData(kRgbTabBgOff,    0xDCu, 0xDCu, 0xE4u); // Platinum folder-tab strip backdrop
    setRGBData(kRgbTabInactOff, 0xCBu, 0xCBu, 0xD4u); // Inactive folder tab
    setRGBData(kRgbReaderOnOff, 0x24u, 0x62u, 0xCEu); // Active Reader Mode & active tab accent blue
    setRGBData(kRgbFindBgOff,   0xE6u, 0xE6u, 0xECu); // Find bar platinum
    // Initialize tabCount = 1, activeTab = 0
    data[kTabCountOff + 3] = 1u;
    data[kActiveTabOff + 3] = 0u;
    auto addPStr = [&](const std::string& s) -> int16_t {
        int16_t off = static_cast<int16_t>(data.size());
        size_t n = std::min<size_t>(s.size(), 255);
        data.push_back(static_cast<uint8_t>(n));
        data.insert(data.end(), s.begin(), s.begin() + static_cast<ptrdiff_t>(n));
        data.push_back(0); // also NUL-terminated for safety
        while (data.size() & 3u) data.push_back(0);
        return off;
    };
    auto addCStr = [&](const std::string& s) -> int16_t {
        int16_t off = static_cast<int16_t>(data.size());
        data.insert(data.end(), s.begin(), s.end());
        data.push_back(0);
        while (data.size() & 3u) data.push_back(0);
        return off;
    };

    int16_t sWinTitle   = addPStr("MacWeb (PowerPC Native - CFM/PEF)");
    int16_t sMApple     = addPStr("\x14");
    int16_t sMAppleIt   = addPStr("About MacWeb (PPC)...");
    int16_t sMFile      = addPStr("File");
    int16_t sMFileIt    = addPStr("New Tab/T;Close Tab/W;-;Home/H;Reload/R;MacRepo/M;-;Quit/Q");
    int16_t sMEdit      = addPStr("Edit");
    int16_t sMEditIt    = addPStr("Copy/C;Select All/A;-;Find.../F;Find Again/G");
    int16_t sMGo        = addPStr("Go");
    int16_t sMGoIt      = addPStr("Back/[;Forward/];JS Test/K;Console;Toggle JS/J;-;Reader Mode;View Page Source/U;Page Info/I;-;Bookmarks.../B;-;Prefer Dark Mode;Load Images;Cookies & Storage...");
    int16_t sMBk        = addPStr("Bookmarks");
    int16_t sMBkIt      = addPStr("Add Bookmark/D;Show All Bookmarks;-");
    int16_t sFindLbl    = addPStr("Find:");
    int16_t sFindPrev   = addPStr("<");
    int16_t sFindNext   = addPStr(">");
    int16_t sFindDone   = addPStr("Done");

    int16_t sBBack      = addPStr("<Back");
    int16_t sBFwd       = addPStr("Fwd>");
    int16_t sBReload    = addPStr("Reload");
    int16_t sBHome      = addPStr("Home");
    int16_t sBRepo      = addPStr("MacRepo");
    int16_t sBJs        = addPStr("JSTest");
    int16_t sBTog       = addPStr("JS+/-");
    int16_t sBCopy      = addPStr("Copy");
    int16_t sBUp        = addPStr("Up");
    int16_t sBDn        = addPStr("Dn");
    int16_t sBReader    = addPStr("Reader");
    int16_t sTabPlus    = addPStr("+");
    int16_t sTabClose   = addPStr("x");

    int16_t cHomeUrl    = addCStr("about:home");
    int16_t cRepoUrl    = addCStr("https://www.macintoshrepository.org/");
    int16_t cJsUrl      = addCStr("about:jstest");
    int16_t cConUrl     = addCStr("about:console");

    // 3. Emit genuine 32-bit Big-Endian PowerPC machine instructions
    //    Register map (non-volatile):
    //      r15..r17 = tab loop scratch during redraw,
    //      r18 = urlSelAll (0/1), r19 = urlFocusTick,
    //      r20 = winPtr, r21 = winW, r22 = winH, r23 = qdBase,
    //      r24 = urlFocused (0/1), r25 = urlLen, r26 = screenW, r27 = screenH
    PPCAsm a;
    a.mflr(0);
    a.stw(0, 8, 1);
    a.stwu(1, -128, 1);

    // Helper: save live URL, title, scrollY, and readerMode into active PPC RAM tab slot!
    auto emitSyncActiveTab = [&]() {
        a.lwz(3, kActiveTabOff, 2);
        a.mulli(3, 3, kTabStride);
        a.addi(4, 2, kTabSlotsOff);
        a.add(30, 4, 3);                      // r30 = &tabSlots[activeTab]
        a.mr(3, 30); a.li(4, 255);
        a.callTVector(impOff(61));            // WebGetUrl(slot->urlC, 255)
        a.addi(3, 30, 256); a.li(4, 15);
        a.callTVector(impOff(62));            // WebGetTitleP(slot->titleP, 15)
        a.callTVector(impOff(63));            // WebGetScrollY() -> r3
        a.stw(3, 304, 30);                    // slot->scrollY = r3
        a.callTVector(impOff(60));            // WebIsReaderMode() -> r3
        a.stw(3, 308, 30);                    // slot->readerOn = r3
    };

    // Helper: SetRect(&kRect, 2, kVpTopY, winW - 1, winH - 16 - (findOpen ? kFindH : 0))
    auto emitVpRect = [&]() {
        a.lwz(7, kFindOpenOff, 2);
        a.mulli(7, 7, static_cast<int16_t>(-kFindH));
        a.add(7, 7, 22);
        a.addi(7, 7, -16);
        a.addi(3, 2, kRectOff); a.li(4, 2); a.li(5, kVpTopY); a.addi(6, 21, -1);
        a.callTVector(impOff(14));
    };

    // Load qdBase -> InitGraf(&qd.thePort), InitFonts, InitWindows, InitMenus, InitCursor
    a.lwz(23, impOff(67), 2);
    a.addi(3, 23, 202);
    a.callTVector(impOff(0)); // InitGraf
    a.callTVector(impOff(1)); // InitFonts
    a.callTVector(impOff(2)); // InitWindows
    a.callTVector(impOff(3)); // InitMenus
    a.callTVector(impOff(4)); // InitCursor

    // Build Menu Bar: Apple (128), File (129), Edit (130), Go (131)
    auto addMenu = [&](int16_t id, int16_t titleOff, int16_t itemsOff) {
        a.li(3, id); a.addi(4, 2, titleOff); a.callTVector(impOff(5)); // NewMenu -> r3
        a.mr(28, 3);
        a.addi(4, 2, itemsOff); a.callTVector(impOff(6));             // AppendMenu
        a.mr(3, 28); a.li(4, 0); a.callTVector(impOff(7));            // InsertMenu
    };
    addMenu(128, sMApple, sMAppleIt);
    addMenu(129, sMFile,  sMFileIt);
    addMenu(130, sMEdit,  sMEditIt);
    addMenu(131, sMGo,    sMGoIt);
    a.stw(28, kGoMenuOff, 2);             // Go MenuHandle
    a.callTVector(impOff(81));            // WebPrefersDarkMode() -> initial checkmark
    a.mr(5, 3);
    a.lwz(3, kGoMenuOff, 2); a.li(4, kGoDarkItem);
    a.callTVector(impOff(82));            // CheckItem(goMenu, Prefer Dark Mode, state)
    a.callTVector(impOff(84));            // WebLoadImages() -> initial checkmark
    a.mr(5, 3);
    a.lwz(3, kGoMenuOff, 2); a.li(4, kGoImgItem);
    a.callTVector(impOff(82));            // CheckItem(goMenu, Load Images, state)
    addMenu(132, sMBk,    sMBkIt);
    a.stw(28, kBkMenuOff, 2);             // keep Bookmarks MenuHandle for live AppendMenu
    // Re-populate Bookmarks menu with any bookmarks saved earlier this session
    a.callTVector(impOff(76));            // WebBookmarkCount() -> r3
    a.mr(16, 3);
    a.li(15, 0);
    a.label("bk_init_loop");
    a.cmpw(15, 16);
    a.bge("bk_init_done");
    a.mr(3, 15); a.addi(4, 2, kBkTitleOff);
    a.callTVector(impOff(77));            // WebBookmarkTitleP(i, &title)
    a.lwz(3, kBkMenuOff, 2); a.addi(4, 2, kBkTitleOff);
    a.callTVector(impOff(6));             // AppendMenu(bkMenu, title)
    a.addi(15, 15, 1);
    a.b("bk_init_loop");
    a.label("bk_init_done");
    a.callTVector(impOff(8)); // DrawMenuBar

    // Read screen dimensions from qd.screenBits.bounds (+86 top, +88 left, +90 bottom, +92 right)
    a.lha(27, 90, 23); // screenH
    a.lha(26, 92, 23); // screenW

    // Create zoomable + growable document window (procID = 8 = zoomDocProc):
    //   bounds = {left=16, top=42, right=screenW-16, bottom=screenH-12}
    a.addi(3, 2, kRectOff);
    a.li(4, 16);
    a.li(5, 42);
    a.addi(6, 26, -16);
    a.addi(7, 27, -12);
    a.callTVector(impOff(14)); // SetRect

    a.li(3, 0);
    a.addi(4, 2, kRectOff);
    a.addi(5, 2, sWinTitle);
    a.li(6, 1);
    a.li(7, 8);  // zoomDocProc (supports Drag + Grow + Zoom + GoAway!)
    a.li(8, -1); // frontmost
    a.li(9, 1);  // goAway
    a.li(10, 0);
    a.callTVector(impOff(12)); // NewCWindow -> r3 = winPtr
    a.mr(20, 3);
    a.callTVector(impOff(13)); // SetPort(winPtr)

    a.addi(21, 26, -32); // winW = screenW - 32
    a.addi(22, 27, -54); // winH = screenH - 54
    a.li(18, 0);         // urlSelAll = 0
    a.li(19, 0);         // urlFocusTick = 0
    a.li(24, 0);         // urlFocused = 0
    a.li(25, 0);         // urlLen = 0

    // Navigate to about:home initially
    a.addi(3, 2, cHomeUrl);
    a.callTVector(impOff(36)); // WebNav("about:home")

    // =========================================================================
    // REDRAW ROUTINE
    // =========================================================================
    a.label("redraw");
    a.mr(3, 20);
    a.callTVector(impOff(13)); // SetPort(winPtr)

    // Keep active PPC RAM tab slot synced with live WebEngine URL/Title/ScrollY/Reader state!
    emitSyncActiveTab();

    // Render LiteHTML + QuickJS + Selection + Scrollbar into viewport (2, kVpTopY, winW - 1, winH - 16 [- kFindH])
    emitVpRect();
    a.mr(3, 20); a.addi(4, 2, kRectOff); a.li(5, 1);
    a.callTVector(impOff(37)); // WebRender(winPtr, &vpRect, 1)

    // Status bar (0, winH - 16, winW - 16, winH) — aligned pixel-for-pixel with DrawGrowIcon!
    a.li(3, 3); a.callTVector(impOff(20)); // TextFont(Geneva)
    a.li(3, 12); a.callTVector(impOff(21));
    a.addi(3, 2, kRectOff); a.li(4, 0); a.addi(5, 22, -16); a.addi(6, 21, -16); a.mr(7, 22);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(15)); // EraseRect
    a.addi(3, 2, kStBufOff); a.callTVector(impOff(48)); // WebGetStatusP
    a.li(3, 6); a.addi(4, 22, -4); a.callTVector(impOff(18));
    a.addi(3, 2, kStBufOff); a.callTVector(impOff(22)); // DrawString

    // Classic bottom-right 16x16 Grow Box + aligned status/scrollbar dividers!
    a.mr(3, 20);
    a.callTVector(impOff(23)); // DrawGrowIcon(winPtr)

    // =========================================================================
    // INLINE FIND-IN-PAGE BAR (y = winH-38 .. winH-16): Find: [query] < > Done  "3 of 12"
    // =========================================================================
    a.lwz(3, kFindOpenOff, 2);
    a.cmpwi(3, 0);
    a.beq("fb_draw_done");
    a.addi(3, 2, kRgbFindBgOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.li(4, 0); a.addi(5, 22, -38); a.mr(6, 21); a.addi(7, 22, -16);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(56));     // PaintRect platinum strip
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.li(3, 0); a.addi(4, 22, -38); a.callTVector(impOff(18));
    a.mr(3, 21); a.addi(4, 22, -38); a.callTVector(impOff(19)); // top divider
    a.li(3, 0); a.addi(4, 22, -17); a.callTVector(impOff(18));
    a.mr(3, 21); a.addi(4, 22, -17); a.callTVector(impOff(19)); // bottom divider
    a.li(3, 8); a.addi(4, 22, -23); a.callTVector(impOff(18));
    a.addi(3, 2, sFindLbl); a.callTVector(impOff(22));      // "Find:"
    // Query text field (44, winH-35, 334, winH-19)
    a.addi(3, 2, kRgbWhiteOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.li(4, 44); a.addi(5, 22, -35); a.li(6, 334); a.addi(7, 22, -19);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(56));
    a.cmpwi(24, 0);
    a.bne("fb_field_unfocused");
    a.addi(3, 2, kRgbBlueOff); a.callTVector(impOff(53));   // focused: 2px blue focus ring
    a.li(3, 2); a.li(4, 2); a.callTVector(impOff(55));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(16));
    a.li(3, 1); a.li(4, 1); a.callTVector(impOff(55));
    a.b("fb_field_text");
    a.label("fb_field_unfocused");
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(16));
    a.label("fb_field_text");
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.li(3, 49); a.addi(4, 22, -23); a.callTVector(impOff(18));
    a.addi(3, 2, kFindQueryOff); a.callTVector(impOff(22));  // query text
    a.cmpwi(24, 0);
    a.bne("fb_no_caret");
    a.addi(3, 2, kFindQueryOff); a.callTVector(impOff(52));  // StringWidth(query)
    a.addi(28, 3, 50);
    a.cmpwi(28, 330); a.ble("fb_caret_ok"); a.li(28, 330); a.label("fb_caret_ok");
    a.mr(3, 28); a.addi(4, 22, -33); a.callTVector(impOff(18));
    a.mr(3, 28); a.addi(4, 22, -21); a.callTVector(impOff(19)); // caret
    a.label("fb_no_caret");
    // Prev / Next / Done buttons
    struct FBtn { int16_t l, r, lblOff; };
    const FBtn fbtns[3] = {{340, 362, sFindPrev}, {366, 388, sFindNext}, {394, 440, sFindDone}};
    for (const auto& fb : fbtns) {
        a.addi(3, 2, kRectOff); a.li(4, fb.l); a.addi(5, 22, -35); a.li(6, fb.r); a.addi(7, 22, -19);
        a.callTVector(impOff(14));
        a.addi(3, 2, kRgbWhiteOff); a.callTVector(impOff(53));
        a.addi(3, 2, kRectOff); a.li(4, 6); a.li(5, 6); a.callTVector(impOff(65)); // PaintRoundRect
        a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
        a.addi(3, 2, kRectOff); a.li(4, 6); a.li(5, 6); a.callTVector(impOff(17)); // FrameRoundRect
        a.li(3, static_cast<int16_t>(fb.l + 8)); a.addi(4, 22, -23);
        a.callTVector(impOff(18));
        a.addi(3, 2, fb.lblOff); a.callTVector(impOff(22));
    }
    // Live match status ("3 of 12" / "Not found")
    a.addi(3, 2, kFindStatusOff); a.callTVector(impOff(74)); // WebFindStatusP
    a.li(3, 452); a.addi(4, 22, -23); a.callTVector(impOff(18));
    a.addi(3, 2, kFindStatusOff); a.callTVector(impOff(22));
    a.label("fb_draw_done");

    // Erase & paint edge-to-edge top toolbar area (0, 0, winW, 42) cleanly over top of divider
    a.addi(3, 2, kRectOff); a.li(4, 0); a.li(5, 0); a.mr(6, 21); a.li(7, 42);
    a.callTVector(impOff(14)); // SetRect
    a.addi(3, 2, kRectOff);
    a.callTVector(impOff(15)); // EraseRect

    // Toolbar buttons (y=3..20) in Geneva
    struct TBtn { int16_t l, r, lblOff; };
    const TBtn tbtns[10] = {
        {  4,  44, sBBack},
        { 48,  84, sBFwd},
        { 88, 136, sBReload},
        {140, 182, sBHome},
        {186, 250, sBRepo},
        {254, 306, sBJs},
        {310, 356, sBTog},
        {360, 400, sBCopy},
        {404, 434, sBUp},
        {438, 468, sBDn},
    };
    for (const auto& b : tbtns) {
        a.addi(3, 2, kRectOff); a.li(4, b.l); a.li(5, 3); a.li(6, b.r); a.li(7, 20);
        a.callTVector(impOff(14)); // SetRect
        a.addi(3, 2, kRectOff); a.li(4, 6); a.li(5, 6);
        a.callTVector(impOff(17)); // FrameRoundRect
        a.li(3, static_cast<int16_t>(b.l + 5)); a.li(4, 15);
        a.callTVector(impOff(18)); // MoveTo
        a.addi(3, 2, b.lblOff);
        a.callTVector(impOff(22)); // DrawString
    }

    // Reader Mode Toolbar Button (x=472..524, y=3..20) — highlighted blue when Reader Mode is active!
    a.addi(3, 2, kRectOff); a.li(4, 472); a.li(5, 3); a.li(6, 524); a.li(7, 20);
    a.callTVector(impOff(14));
    a.callTVector(impOff(60)); // WebIsReaderMode() -> r3
    a.cmpwi(3, 0);
    a.beq("btn_reader_off");
    a.addi(3, 2, kRgbReaderOnOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.li(4, 6); a.li(5, 6); a.callTVector(impOff(65)); // PaintRoundRect
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.li(4, 6); a.li(5, 6); a.callTVector(impOff(17)); // FrameRoundRect
    a.addi(3, 2, kRgbWhiteOff); a.callTVector(impOff(53));
    a.li(3, 478); a.li(4, 15); a.callTVector(impOff(18));
    a.addi(3, 2, sBReader); a.callTVector(impOff(22));
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.b("btn_reader_done");
    a.label("btn_reader_off");
    a.addi(3, 2, kRectOff); a.li(4, 6); a.li(5, 6); a.callTVector(impOff(17)); // FrameRoundRect
    a.li(3, 478); a.li(4, 15); a.callTVector(impOff(18));
    a.addi(3, 2, sBReader); a.callTVector(impOff(22));
    a.label("btn_reader_done");

    // URL Box (4, 23, winW - 4, 39): crisp 2px blue focus ring, soft-blue Cmd+A/Cmd+L highlight,
    // and blinking vertical text caret '|' when focused!
    a.addi(3, 2, kRectOff); a.li(4, 4); a.li(5, 23); a.addi(6, 21, -4); a.li(7, 39);
    a.callTVector(impOff(14));
    a.cmpwi(24, 0);
    a.beq("url_frame_unfocused");

    // Focused: 2px blue focus ring (#0066FF)
    a.addi(3, 2, kRgbBlueOff);  a.callTVector(impOff(53)); // RGBForeColor(&kRgbBlue)
    a.li(3, 2); a.li(4, 2);     a.callTVector(impOff(55)); // PenSize(2, 2)
    a.addi(3, 2, kRectOff);     a.callTVector(impOff(16)); // FrameRect
    a.li(3, 1); a.li(4, 1);     a.callTVector(impOff(55)); // PenSize(1, 1)
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53)); // RGBForeColor(&kRgbBlack)

    // If urlSelAll != 0 && urlLen > 0, paint soft Mac OS 7.5.5 selection highlight (#B0D2FF) behind URL text!
    a.cmpwi(18, 0);
    a.beq("draw_url_str");
    a.cmpwi(25, 0);
    a.ble("draw_url_str");
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(52));  // r3 = StringWidth(&urlBuf)
    a.addi(28, 3, 10);          // selRight = 8 + width + 2
    a.addi(29, 21, -7);         // maxSelRight = winW - 7
    a.cmpw(28, 29);
    a.ble("sel_x_ok");
    a.mr(28, 29);
    a.label("sel_x_ok");
    a.addi(3, 2, kRectOff); a.li(4, 7); a.li(5, 25); a.mr(6, 28); a.li(7, 37);
    a.callTVector(impOff(14));  // SetRect(&kRect, 7, 25, selRight, 37)
    a.addi(3, 2, kRgbSelBgOff); a.callTVector(impOff(53)); // RGBForeColor(&kRgbSelBg)
    a.addi(3, 2, kRectOff);     a.callTVector(impOff(56)); // PaintRect
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53)); // RGBForeColor(&kRgbBlack)
    a.b("draw_url_str");

    a.label("url_frame_unfocused");
    a.addi(3, 2, kRectOff);
    a.callTVector(impOff(16)); // FrameRect (1px black)
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(47)); // WebGetUrlP

    a.label("draw_url_str");
    a.li(3, 8); a.li(4, 34); a.callTVector(impOff(18)); // MoveTo
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(22)); // DrawString

    // Draw blinking vertical text caret '|' at end of URL when focused and not select-all!
    a.cmpwi(24, 0);
    a.beq("after_url_caret");
    a.cmpwi(18, 0);
    a.bne("after_url_caret");
    a.callTVector(impOff(54));  // r3 = TickCount()
    a.subf(3, 19, 3);           // r3 = TickCount() - urlFocusTick
    a.andi_(3, 3, 32u);         // blink phase (~0.53s ON / ~0.53s OFF, solid immediately on focus/type!)
    a.cmpwi(3, 0);
    a.bne("after_url_caret");
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(52));  // r3 = StringWidth(&urlBuf)
    a.addi(28, 3, 9);           // caretX = 8 + width + 1
    a.addi(29, 21, -8);         // maxCaretX = winW - 8
    a.cmpw(28, 29);
    a.ble("caret_x_ok");
    a.mr(28, 29);
    a.label("caret_x_ok");
    a.li(3, 2); a.li(4, 1); a.callTVector(impOff(55)); // PenSize(2, 1)
    a.mr(3, 28); a.li(4, 25); a.callTVector(impOff(18)); // MoveTo(caretX, 25)
    a.mr(3, 28); a.li(4, 35); a.callTVector(impOff(19)); // LineTo(caretX, 35)
    a.li(3, 1); a.li(4, 1); a.callTVector(impOff(55)); // PenSize(1, 1)
    a.label("after_url_caret");

    // Toolbar bottom divider line (0, 42) -> (winW, 42)
    a.li(3, 0); a.li(4, 42); a.callTVector(impOff(18));
    a.mr(3, 21); a.li(4, 42); a.callTVector(impOff(19));

    // =========================================================================
    // CLASSIC MAC OS 7.5.5 FOLDER-TAB STRIP (y = 43..64, up to 6 PPC RAM tabs!)
    // =========================================================================
    a.addi(3, 2, kRgbTabBgOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.li(4, 0); a.li(5, 43); a.mr(6, 21); a.li(7, 64);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(56)); // PaintRect platinum strip
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.li(3, 0); a.li(4, 64); a.callTVector(impOff(18));
    a.mr(3, 21); a.li(4, 64); a.callTVector(impOff(19)); // bottom seam at y=64

    a.lwz(17, kTabCountOff, 2);  // r17 = tabCount
    a.lwz(28, kActiveTabOff, 2); // r28 = activeTab
    a.li(16, 0);                 // r16 = i (0..tabCount-1)

    a.label("tab_draw_loop");
    a.cmpw(16, 17);
    a.bge("tab_draw_plus");
    a.mulli(15, 16, 140);
    a.addi(15, 15, 6);           // r15 = tabLeft = 6 + i * 140
    a.addi(29, 15, 136);         // r29 = tabRight = tabLeft + 136
    a.addi(3, 21, -28);
    a.cmpw(29, 3);
    a.bgt("tab_draw_plus");

    a.cmpw(16, 28);
    a.bne("tab_draw_inactive");

    // Active Folder Tab: crisp white interior merging seamlessly into viewport + 2px blue top accent!
    a.addi(3, 2, kRgbWhiteOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.mr(4, 15); a.li(5, 44); a.mr(6, 29); a.li(7, 65);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(56));
    a.addi(3, 2, kRgbReaderOnOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.addi(4, 15, 1); a.li(5, 44); a.addi(6, 29, -1); a.li(7, 46);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(56));
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.mr(3, 15); a.li(4, 64); a.callTVector(impOff(18));
    a.mr(3, 15); a.li(4, 44); a.callTVector(impOff(19));
    a.mr(3, 29); a.li(4, 44); a.callTVector(impOff(19));
    a.mr(3, 29); a.li(4, 64); a.callTVector(impOff(19));
    a.b("tab_draw_text");

    a.label("tab_draw_inactive");
    a.addi(3, 2, kRgbTabInactOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.mr(4, 15); a.li(5, 46); a.mr(6, 29); a.li(7, 64);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(56));
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(16)); // FrameRect

    a.label("tab_draw_text");
    a.mulli(3, 16, kTabStride);
    a.addi(4, 2, kTabSlotsOff);
    a.add(30, 4, 3);
    a.addi(3, 15, 7); a.li(4, 59); a.callTVector(impOff(18));
    a.addi(3, 30, 256); a.callTVector(impOff(22)); // DrawString(slot->titleP)
    a.cmpwi(17, 1);
    a.ble("tab_draw_next");
    a.addi(3, 29, -13); a.li(4, 59); a.callTVector(impOff(18));
    a.addi(3, 2, sTabClose); a.callTVector(impOff(22)); // DrawString("x")
    a.label("tab_draw_next");
    a.addi(16, 16, 1);
    a.b("tab_draw_loop");

    // Draw [+] New Tab button when tabCount < 6
    a.label("tab_draw_plus");
    a.cmpwi(17, kMaxTabs);
    a.bge("tab_draw_done");
    a.mulli(15, 17, 140);
    a.addi(15, 15, 6);
    a.addi(29, 15, 22);
    a.cmpw(29, 21);
    a.bge("tab_draw_done");
    a.addi(3, 2, kRgbWhiteOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.mr(4, 15); a.li(5, 46); a.mr(6, 29); a.li(7, 62);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.li(4, 4); a.li(5, 4); a.callTVector(impOff(65)); // PaintRoundRect
    a.addi(3, 2, kRgbBlackOff); a.callTVector(impOff(53));
    a.addi(3, 2, kRectOff); a.li(4, 4); a.li(5, 4); a.callTVector(impOff(17)); // FrameRoundRect
    a.addi(3, 15, 7); a.li(4, 58); a.callTVector(impOff(18));
    a.addi(3, 2, sTabPlus); a.callTVector(impOff(22));
    a.label("tab_draw_done");

    // =========================================================================
    // MAIN EVENT LOOP
    // =========================================================================
    a.label("ev_loop");
    a.li(3, -1);                  // everyEvent (0xFFFF)
    a.addi(4, 2, kEvtOff);        // &evt
    a.li(5, 1);                   // sleep = 1 tick
    a.li(6, 0);                   // mouseRgn = nil
    a.callTVector(impOff(24));    // WaitNextEvent
    a.cmpwi(3, 0);
    a.beq("check_poll");

    a.lhz(28, kEvtOff + 0, 2);    // evt.what
    a.cmpwi(28, 1); a.beq("ev_mousedown");
    a.cmpwi(28, 3); a.beq("ev_keydown");
    a.cmpwi(28, 5); a.beq("ev_keydown"); // autoKey
    a.cmpwi(28, 6); a.beq("ev_update");
    a.b("check_poll");

    // Live auto-refresh poll on idle!
    a.label("check_poll");
    a.callTVector(impOff(40)); // WebPoll()
    a.cmpwi(3, 0);
    a.bne("redraw");
    a.b("ev_loop");

    // updateEvt
    a.label("ev_update");
    a.mr(3, 20); a.callTVector(impOff(25)); // BeginUpdate
    a.mr(3, 20); a.callTVector(impOff(26)); // EndUpdate
    a.b("redraw");

    // =========================================================================
    // KEYBOARD HANDLING (MenuKey Cmd shortcuts, URL Bar editing, WebKey, Scroll)
    // =========================================================================
    a.label("ev_keydown");
    a.lwz(28, kEvtOff + 2, 2);    // evt.message
    a.andi_(28, 28, 0x00FFu);     // r28 = ascii
    a.lhz(29, kEvtOff + 14, 2);   // r29 = modifiers

    // Command key held? (0x0100)
    a.andi_(3, 29, 0x0100u);
    a.cmpwi(3, 0);
    a.beq("key_no_cmd");
    // Cmd+Shift+R: toggle Reader Mode! (Must precede MenuKey so plain Cmd+R still Reloads!)
    a.andi_(3, 29, 0x0200u);
    a.cmpwi(3, 0);
    a.beq("cmd_not_shift_r");
    a.cmpwi(28, 'r'); a.beq("act_reader");
    a.cmpwi(28, 'R'); a.beq("act_reader");
    a.cmpwi(28, 'g'); a.beq("act_find_prev"); // Cmd+Shift+G: Find Previous
    a.cmpwi(28, 'G'); a.beq("act_find_prev");
    a.cmpwi(28, 'i'); a.beq("act_loadimg");   // Cmd+Shift+I: Load Images toggle (plain Cmd+I = Page Info)
    a.cmpwi(28, 'I'); a.beq("act_loadimg");
    a.label("cmd_not_shift_r");
    // Cmd+L: focus & highlight URL bar (classic browser shortcut!)
    a.cmpwi(28, 'l'); a.beq("cmd_focus_url");
    a.cmpwi(28, 'L'); a.beq("cmd_focus_url");
    // URL bar focused clipboard / select-all shortcuts (Cmd+A/C/X/V)
    a.cmpwi(24, 0);
    a.beq("cmd_try_menu");
    a.cmpwi(28, 'a'); a.beq("url_selall");
    a.cmpwi(28, 'A'); a.beq("url_selall");
    a.cmpwi(28, 'c'); a.beq("url_copy");
    a.cmpwi(28, 'C'); a.beq("url_copy");
    a.cmpwi(28, 'x'); a.beq("url_cut");
    a.cmpwi(28, 'X'); a.beq("url_cut");
    a.cmpwi(28, 'v'); a.beq("url_paste");
    a.cmpwi(28, 'V'); a.beq("url_paste");
    a.label("cmd_try_menu");
    // Try MenuKey first (handles Cmd+C/A/Q/R/H/M/T/D/J/[/])!
    a.mr(3, 28);
    a.callTVector(impOff(10)); // MenuKey(ascii)
    a.cmpwi(3, 0);
    a.bne("dispatch_menu");
    // Fallback to WebKey (Cmd+X/V/etc.)
    a.mr(3, 28); a.mr(4, 29);
    a.callTVector(impOff(39)); // WebKey(ascii, mods)
    a.cmpwi(3, 0);
    a.bne("redraw");
    a.b("ev_loop");

    a.label("cmd_focus_url");
    a.li(24, 1);
    a.li(3, 1); a.callTVector(impOff(51)); // WebSetUrlFocus(1)
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(47));             // WebGetUrlP(&urlBuf)
    a.lbz(25, kUrlBufOff, 2);              // urlLen = urlBuf[0]
    a.li(18, 0);
    a.cmpwi(25, 0);
    a.ble("cmd_focus_url_tick");
    a.li(18, 1);                           // highlight full URL on Cmd+L!
    a.label("cmd_focus_url_tick");
    a.callTVector(impOff(54));             // TickCount()
    a.mr(19, 3);
    a.b("redraw");

    a.label("url_selall");
    a.cmpwi(25, 0);
    a.ble("ev_loop");
    a.li(18, 1);
    a.b("redraw");

    a.label("url_copy");
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(58));             // WebSetClipboardP(&urlBuf)
    a.b("ev_loop");

    a.label("url_cut");
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(58));             // WebSetClipboardP(&urlBuf)
    a.li(25, 0);
    a.stb(25, kUrlBufOff, 2);
    a.li(18, 0);
    a.callTVector(impOff(54));             // TickCount()
    a.mr(19, 3);
    a.b("redraw");

    a.label("url_paste");
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(57));             // WebGetClipboardP(&urlBuf)
    a.cmpwi(3, 0);
    a.ble("ev_loop");
    a.lbz(25, kUrlBufOff, 2);
    a.li(18, 0);
    a.callTVector(impOff(54));             // TickCount()
    a.mr(19, 3);
    a.b("redraw");

    a.label("key_no_cmd");
    // URL Bar focused?
    a.cmpwi(24, 0);
    a.beq("key_not_url");
    a.cmpwi(28, 13);  a.beq("url_commit"); // Return
    a.cmpwi(28, 3);   a.beq("url_commit"); // Enter
    a.cmpwi(28, 27);  a.beq("url_cancel"); // Escape
    a.cmpwi(28, 8);   a.beq("url_bs");     // Backspace
    a.cmpwi(28, 127); a.beq("url_bs");     // Forward Delete
    a.cmpwi(28, 28);  a.beq("url_desel");  // Left arrow
    a.cmpwi(28, 29);  a.beq("url_desel");  // Right arrow
    a.cmpwi(28, 1);   a.beq("url_desel");  // Home
    a.cmpwi(28, 4);   a.beq("url_desel");  // End
    a.cmpwi(28, 32);  a.blt("ev_loop");
    a.cmpwi(28, 126); a.bgt("ev_loop");
    // If URL is highlighted (urlSelAll != 0), typing replaces it cleanly!
    a.cmpwi(18, 0);
    a.beq("url_type_append");
    a.li(25, 0);
    a.li(18, 0);
    a.label("url_type_append");
    a.cmpwi(25, 195); a.bge("ev_loop");
    // Append char to urlBuf[1 + urlLen], increment urlLen, store urlBuf[0]
    a.addi(4, 2, static_cast<int16_t>(kUrlBufOff + 1));
    a.stbx(28, 4, 25);
    a.addi(25, 25, 1);
    a.stb(25, kUrlBufOff, 2);
    a.callTVector(impOff(54));             // refresh caret blink phase
    a.mr(19, 3);
    a.b("redraw");

    a.label("url_desel");
    a.cmpwi(18, 0);
    a.beq("ev_loop");
    a.li(18, 0);
    a.callTVector(impOff(54));
    a.mr(19, 3);
    a.b("redraw");

    a.label("url_bs");
    a.cmpwi(18, 0);
    a.beq("url_bs_one");
    // Delete entire highlighted URL!
    a.li(25, 0);
    a.stb(25, kUrlBufOff, 2);
    a.li(18, 0);
    a.callTVector(impOff(54));
    a.mr(19, 3);
    a.b("redraw");
    a.label("url_bs_one");
    a.cmpwi(25, 0); a.ble("ev_loop");
    a.addi(25, 25, -1);
    a.stb(25, kUrlBufOff, 2);
    a.callTVector(impOff(54));
    a.mr(19, 3);
    a.b("redraw");

    a.label("url_cancel");
    a.li(24, 0);
    a.li(18, 0);
    a.li(3, 0); a.callTVector(impOff(51)); // WebSetUrlFocus(0)
    a.b("redraw");

    a.label("url_commit");
    a.li(24, 0);
    a.li(18, 0);
    a.li(3, 0); a.callTVector(impOff(51)); // WebSetUrlFocus(0)
    // Null-terminate urlBuf[1 + urlLen] and call WebNav(&urlBuf[1])
    a.addi(4, 2, static_cast<int16_t>(kUrlBufOff + 1));
    a.li(5, 0);
    a.stbx(5, 4, 25);
    a.addi(3, 2, static_cast<int16_t>(kUrlBufOff + 1));
    a.callTVector(impOff(36)); // WebNav
    a.b("redraw");

    a.label("key_not_url");
    // Inline Find bar captures typing while open (Return = next, Shift+Return = prev, Esc = close)
    a.lwz(3, kFindOpenOff, 2);
    a.cmpwi(3, 0);
    a.beq("key_web");
    a.cmpwi(28, 13);  a.beq("find_ret");
    a.cmpwi(28, 3);   a.beq("find_ret");
    a.cmpwi(28, 27);  a.beq("act_find_close");
    a.cmpwi(28, 8);   a.beq("find_bs");
    a.cmpwi(28, 127); a.beq("find_bs");
    a.cmpwi(28, 32);  a.blt("key_web");
    a.cmpwi(28, 126); a.bgt("key_web");
    a.lbz(5, kFindQueryOff, 2);
    a.cmpwi(5, 60); a.bge("ev_loop");
    a.addi(4, 2, static_cast<int16_t>(kFindQueryOff + 1));
    a.stbx(28, 4, 5);
    a.addi(5, 5, 1);
    a.stb(5, kFindQueryOff, 2);
    a.b("find_research");
    a.label("find_bs");
    a.lbz(5, kFindQueryOff, 2);
    a.cmpwi(5, 0); a.ble("ev_loop");
    a.addi(5, 5, -1);
    a.stb(5, kFindQueryOff, 2);
    a.b("find_research");
    a.label("find_ret");
    a.andi_(3, 29, 0x0200u);
    a.cmpwi(3, 0);
    a.bne("act_find_prev");
    a.b("act_find_next");

    a.label("key_web");
    // Forward key to focused HTML <input>/<textarea> via WebKey first!
    a.mr(3, 28); a.mr(4, 29);
    a.callTVector(impOff(39)); // WebKey
    a.cmpwi(3, 0);
    a.bne("redraw");

    // Browser navigation & scroll hotkeys
    a.cmpwi(28, 'q'); a.beq("do_exit");
    a.cmpwi(28, 'Q'); a.beq("do_exit");
    a.cmpwi(28, 27);  a.beq("do_exit");
    a.cmpwi(28, 31);  a.beq("key_down");
    a.cmpwi(28, 30);  a.beq("key_up");
    a.cmpwi(28, 12);  a.beq("key_pgdn");
    a.cmpwi(28, ' '); a.beq("key_pgdn");
    a.cmpwi(28, 11);  a.beq("key_pgup");
    a.cmpwi(28, 1);   a.beq("key_top");
    a.cmpwi(28, 4);   a.beq("key_end");
    a.cmpwi(28, 'b'); a.beq("act_back");
    a.cmpwi(28, 'h'); a.beq("act_home");
    a.cmpwi(28, 'm'); a.beq("act_repo");
    a.cmpwi(28, 'j'); a.beq("act_togjs");
    a.b("ev_loop");

    // =========================================================================
    // MOUSE DOWN HANDLING
    // =========================================================================
    a.label("ev_mousedown");
    a.lwz(3, kEvtOff + 10, 2); // evt.where
    a.addi(4, 2, kHitWinOff);
    a.callTVector(impOff(27)); // FindWindow -> r3 = partCode
    a.mr(28, 3);
    a.cmpwi(28, 1); a.beq("do_menu");   // inMenuBar
    a.cmpwi(28, 6); a.beq("do_goaway"); // inGoAway
    a.cmpwi(28, 4); a.beq("do_drag");   // inDrag
    a.cmpwi(28, 5); a.beq("do_grow");   // inGrow
    a.cmpwi(28, 7); a.beq("do_zoom");   // inZoomIn
    a.cmpwi(28, 8); a.beq("do_zoom");   // inZoomOut
    a.cmpwi(28, 3); a.bne("ev_loop");   // inContent

    // Convert global click to local coords in scratch Point
    a.mr(3, 20); a.callTVector(impOff(13)); // SetPort(winPtr)
    a.lwz(3, kEvtOff + 10, 2);
    a.stw(3, kPtOff, 2);
    a.addi(3, 2, kPtOff);
    a.callTVector(impOff(28)); // GlobalToLocal
    a.lha(30, kPtOff + 0, 2);  // r30 = localY
    a.lha(29, kPtOff + 2, 2);  // r29 = localX

    // Toolbar row (localY < 22)?
    a.cmpwi(30, 22);
    a.bge("click_not_tb");
    a.cmpwi(24, 0);
    a.beq("click_tb_dispatch");
    a.li(24, 0);
    a.li(18, 0);
    a.li(3, 0); a.callTVector(impOff(51)); // WebSetUrlFocus(0)
    a.label("click_tb_dispatch");
    a.cmpwi(29, 46);  a.blt("act_back");
    a.cmpwi(29, 86);  a.blt("act_fwd");
    a.cmpwi(29, 138); a.blt("act_reload");
    a.cmpwi(29, 184); a.blt("act_home");
    a.cmpwi(29, 252); a.blt("act_repo");
    a.cmpwi(29, 308); a.blt("act_jstest");
    a.cmpwi(29, 358); a.blt("act_togjs");
    a.cmpwi(29, 402); a.blt("act_copy");
    a.cmpwi(29, 436); a.blt("key_up");
    a.cmpwi(29, 470); a.blt("key_down");
    a.cmpwi(29, 528); a.blt("act_reader");
    a.b("ev_loop");

    // URL Bar row (22 <= localY < 42)?
    a.label("click_not_tb");
    a.cmpwi(30, 42);
    a.bge("click_not_url");
    a.cmpwi(24, 0);
    a.bne("click_url_keep");
    a.li(24, 1);
    a.li(3, 1); a.callTVector(impOff(51)); // WebSetUrlFocus(1)
    a.addi(3, 2, kUrlBufOff);
    a.callTVector(impOff(47));             // WebGetUrlP(&urlBuf)
    a.lbz(25, kUrlBufOff, 2);              // urlLen = urlBuf[0]
    a.label("click_url_keep");
    a.li(18, 0);                           // caret at end on single-click (Cmd+A/Cmd+L selects all!)
    a.callTVector(impOff(54));             // TickCount() -> caret solid immediately!
    a.mr(19, 3);
    a.b("redraw");

    // Classic Mac Folder-Tab Strip (42 <= localY < 64)?
    a.label("click_not_url");
    a.cmpwi(30, 64);
    a.bge("click_viewport");
    a.cmpwi(24, 0);
    a.beq("click_tab_bar");
    a.li(24, 0); a.li(18, 0);
    a.li(3, 0); a.callTVector(impOff(51)); // WebSetUrlFocus(0)
    a.label("click_tab_bar");
    a.cmpwi(29, 6);
    a.blt("ev_loop");
    a.addi(3, 29, -6);
    a.li(4, 140);
    a.divw(28, 3, 4);            // r28 = clicked tab index
    a.mulli(5, 28, 140);
    a.subf(29, 5, 3);            // r29 = localX inside slot (0..139)
    a.lwz(17, kTabCountOff, 2);  // r17 = tabCount
    a.cmpw(28, 17);
    a.blt("click_existing_tab");
    a.bne("ev_loop");
    // Clicked right after last tab: [+] New Tab button?
    a.cmpwi(17, kMaxTabs); a.bge("ev_loop");
    a.cmpwi(29, 24); a.blt("act_newtab");
    a.b("ev_loop");

    a.label("click_existing_tab");
    a.cmpwi(29, 136); a.bge("ev_loop");
    a.cmpwi(17, 1); a.ble("click_tab_switch");
    a.cmpwi(29, 118); a.blt("click_tab_switch");
    a.mr(3, 28);
    a.b("close_tab_r3");
    a.label("click_tab_switch");
    a.mr(3, 28);
    a.b("switch_tab_r3");

    // Web Viewport click / text selection / scrollbar drag!
    a.label("click_viewport");
    // Inline Find bar row (winH-38 <= localY < winH-16) when open
    a.lwz(3, kFindOpenOff, 2);
    a.cmpwi(3, 0);
    a.beq("click_vp_main");
    a.addi(4, 22, -38);
    a.cmpw(30, 4);
    a.blt("click_vp_main");
    a.addi(4, 22, -16);
    a.cmpw(30, 4);
    a.bge("ev_loop");
    a.cmpwi(24, 0);
    a.beq("click_fb_hit");
    a.li(24, 0);
    a.li(18, 0);
    a.li(3, 0); a.callTVector(impOff(51)); // WebSetUrlFocus(0) -> Find field takes focus
    a.label("click_fb_hit");
    a.cmpwi(29, 338); a.blt("redraw");
    a.cmpwi(29, 364); a.blt("act_find_prev");
    a.cmpwi(29, 390); a.blt("act_find_next");
    a.cmpwi(29, 444); a.blt("act_find_close");
    a.b("redraw");
    a.label("click_vp_main");
    a.cmpwi(24, 0);
    a.beq("click_vp_do");
    a.li(24, 0);
    a.li(18, 0);
    a.li(3, 0); a.callTVector(impOff(51)); // WebSetUrlFocus(0)
    a.label("click_vp_do");
    a.mr(3, 29); a.addi(4, 30, static_cast<int16_t>(-kVpTopY));
    a.callTVector(impOff(86)); // WebCursorAt(vx, vy)
    emitVpRect(); // SetRect(&vpRect) honoring the Find bar
    a.mr(3, 29); a.mr(4, 30); a.addi(5, 2, kRectOff); a.li(6, 0);
    a.callTVector(impOff(38)); // WebClick(localX, localY, &vpRect, 0)
    a.b("redraw");

    // Menu Bar Selection -> dispatch_menu
    a.label("do_menu");
    a.lwz(3, kEvtOff + 10, 2);
    a.callTVector(impOff(9)); // MenuSelect(evt.where) -> r3 = (menuID<<16)|item

    a.label("dispatch_menu");
    a.mr(28, 3);
    a.li(3, 0); a.callTVector(impOff(11)); // HiliteMenu(0)
    a.cmpwi(28, 0); a.beq("ev_loop");
    a.srwi16(29, 28);                      // r29 = menuID
    a.andi_(30, 28, 0xFFFFu);              // r30 = item

    a.cmpwi(29, 128); a.beq("act_home");   // Apple -> About/Home
    a.cmpwi(29, 129); a.beq("m_file");
    a.cmpwi(29, 130); a.beq("m_edit");
    a.cmpwi(29, 131); a.beq("m_go");
    a.cmpwi(29, 132); a.beq("m_bk");
    a.b("ev_loop");

    a.label("m_file");
    a.cmpwi(30, 1); a.beq("act_newtab");
    a.cmpwi(30, 2); a.beq("act_closetab");
    a.cmpwi(30, 4); a.beq("act_home");
    a.cmpwi(30, 5); a.beq("act_reload");
    a.cmpwi(30, 6); a.beq("act_repo");
    a.cmpwi(30, 8); a.beq("do_exit");
    a.b("ev_loop");

    a.label("m_edit");
    a.cmpwi(30, 1); a.beq("act_copy");
    a.cmpwi(30, 2); a.beq("act_selall");
    a.cmpwi(30, 4); a.beq("act_find_open");
    a.cmpwi(30, 5); a.beq("act_find_next");
    a.b("ev_loop");

    a.label("m_bk");
    a.cmpwi(30, 1); a.beq("act_bk_add");
    a.cmpwi(30, 2); a.beq("act_bk_show");
    a.cmpwi(30, 4); a.blt("ev_loop");
    a.addi(3, 30, -4);                     // bookmark index = item - 4
    a.callTVector(impOff(78));             // WebNavBookmark(idx)
    a.b("redraw");

    a.label("m_go");
    a.cmpwi(30, 1); a.beq("act_back");
    a.cmpwi(30, 2); a.beq("act_fwd");
    a.cmpwi(30, 3); a.beq("act_jstest");
    a.cmpwi(30, 4); a.beq("act_console");
    a.cmpwi(30, 5); a.beq("act_togjs");
    a.cmpwi(30, 7); a.beq("act_reader");
    a.cmpwi(30, 8); a.beq("act_viewsrc");
    a.cmpwi(30, 9); a.beq("act_pageinfo");
    a.cmpwi(30, 11); a.beq("act_bk_show");
    a.cmpwi(30, kGoDarkItem); a.beq("act_dark");
    a.cmpwi(30, kGoImgItem); a.beq("act_loadimg");
    a.cmpwi(30, kGoStorageItem); a.beq("act_storage");
    a.b("ev_loop");

    // Window Management (GoAway, DragWindow w/ live XOR frame, GrowWindow, ZoomWindow)
    a.label("do_goaway");
    a.lwz(3, kHitWinOff, 2);
    a.lwz(4, kEvtOff + 10, 2);
    a.callTVector(impOff(32)); // TrackGoAway
    a.cmpwi(3, 0);
    a.bne("do_exit");
    a.b("ev_loop");

    a.label("do_drag");
    a.lwz(3, kHitWinOff, 2);
    a.lwz(4, kEvtOff + 10, 2);
    a.addi(5, 23, 86);         // &qd.screenBits.bounds
    a.callTVector(impOff(29)); // DragWindow (live dotted gray XOR outline frame!)
    a.b("redraw");

    a.label("do_grow");
    a.addi(3, 2, kBBoxOff); a.li(4, 280); a.li(5, 140); a.mr(6, 26); a.mr(7, 27);
    a.callTVector(impOff(14)); // SetRect(&bBox, minW=280, minH=140, screenW, screenH)
    a.lwz(3, kHitWinOff, 2);
    a.lwz(4, kEvtOff + 10, 2);
    a.addi(5, 2, kBBoxOff);
    a.callTVector(impOff(30)); // GrowWindow -> (newH<<16)|newW
    a.cmpwi(3, 0);
    a.beq("ev_loop");
    a.andi_(21, 3, 0xFFFFu);   // winW = newW
    a.srwi16(22, 3);           // winH = newH
    a.mr(3, 20); a.mr(4, 21); a.mr(5, 22); a.li(6, 1);
    a.callTVector(impOff(31)); // SizeWindow(winPtr, newW, newH, true)
    a.b("redraw");

    a.label("do_zoom");
    a.lwz(3, kHitWinOff, 2);
    a.lwz(4, kEvtOff + 10, 2);
    a.mr(5, 28);
    a.callTVector(impOff(33)); // TrackBox
    a.cmpwi(3, 0);
    a.beq("ev_loop");
    a.lwz(3, kHitWinOff, 2);
    a.mr(4, 28);
    a.li(5, 1);
    a.callTVector(impOff(34)); // ZoomWindow
    // Sync winW/winH from updated winPtr->portRect (+16 top, +18 left, +20 bottom, +22 right)
    a.lha(3, 18, 20); a.lha(4, 22, 20); a.subf(21, 3, 4);
    a.lha(3, 16, 20); a.lha(4, 20, 20); a.subf(22, 3, 4);
    a.b("redraw");

    // Browser Action Dispatch
    a.label("act_back");    a.callTVector(impOff(42)); a.b("redraw");
    a.label("act_fwd");     a.callTVector(impOff(43)); a.b("redraw");
    a.label("act_reload");  a.callTVector(impOff(44)); a.b("redraw");
    a.label("act_home");    a.callTVector(impOff(45)); a.b("redraw");
    a.label("act_togjs");   a.callTVector(impOff(46)); a.b("redraw");
    a.label("act_reader");  a.callTVector(impOff(59)); a.b("redraw");
    a.label("act_copy");    a.li(3, 0); a.li(4, 0); a.callTVector(impOff(49)); a.b("redraw");
    a.label("act_selall");  a.callTVector(impOff(50)); a.b("redraw");
    a.label("act_repo");    a.addi(3, 2, cRepoUrl); a.callTVector(impOff(36)); a.b("redraw");
    a.label("act_jstest");  a.addi(3, 2, cJsUrl);   a.callTVector(impOff(36)); a.b("redraw");
    a.label("act_console"); a.addi(3, 2, cConUrl);  a.callTVector(impOff(36)); a.b("redraw");

    // Multi-Tab Actions (New Tab Cmd+T, Switch Tab, Close Tab Cmd+W)
    a.label("act_newtab");
    a.lwz(17, kTabCountOff, 2);
    a.cmpwi(17, kMaxTabs);
    a.bge("ev_loop");
    emitSyncActiveTab();
    a.stw(17, kActiveTabOff, 2); // activeTab = old tabCount
    a.addi(3, 17, 1);
    a.stw(3, kTabCountOff, 2);   // ++tabCount
    a.addi(3, 2, cHomeUrl);
    a.callTVector(impOff(36));   // WebNav("about:home")
    a.li(3, 0); a.callTVector(impOff(64)); // WebSetScrollY(0)
    a.b("redraw");

    // View Page Source (Cmd+U) / Page Info (Cmd+I): open host-built HTML in a NEW folder tab
    // (built from the current page BEFORE switching; reuses the active tab when 6 tabs are open).
    auto emitOpenGeneratedTab = [&](const std::string& lbl, int importIdx) {
        a.label(lbl);
        a.lwz(17, kTabCountOff, 2);
        a.cmpwi(17, kMaxTabs);
        a.bge(lbl + "_build");
        emitSyncActiveTab();
        a.lwz(17, kTabCountOff, 2);
        a.stw(17, kActiveTabOff, 2); // activeTab = old tabCount
        a.addi(3, 17, 1);
        a.stw(3, kTabCountOff, 2);   // ++tabCount
        a.label(lbl + "_build");
        a.callTVector(impOff(importIdx));
        a.li(3, 0); a.callTVector(impOff(64)); // WebSetScrollY(0)
        a.b("redraw");
    };
    emitOpenGeneratedTab("act_viewsrc", 68);
    emitOpenGeneratedTab("act_pageinfo", 69);
    emitOpenGeneratedTab("act_bk_show", 79);  // Go -> Bookmarks... (about:bookmarks page)
    emitOpenGeneratedTab("act_storage", 85);  // Go -> Cookies & Storage... (about:storage page)

    // Bookmarks: Cmd+D adds current page + appends it live to the Bookmarks menu
    a.label("act_bk_add");
    a.callTVector(impOff(75));             // WebAddBookmark() -> new index or -1 (duplicate)
    a.cmpwi(3, 0);
    a.blt("redraw");
    a.addi(4, 2, kBkTitleOff);
    a.callTVector(impOff(77));             // WebBookmarkTitleP(idx, &title)
    a.lwz(3, kBkMenuOff, 2); a.addi(4, 2, kBkTitleOff);
    a.callTVector(impOff(6));              // AppendMenu(bkMenu, title)
    a.b("redraw");

    // Go -> Prefer Dark Mode: toggle prefers-color-scheme + live checkmark
    a.label("act_dark");
    a.callTVector(impOff(81));             // WebPrefersDarkMode()
    a.li(28, 1);
    a.cmpwi(3, 0);
    a.beq("act_dark_set");
    a.li(28, 0);
    a.label("act_dark_set");
    a.mr(3, 28);
    a.callTVector(impOff(80));             // WebSetPrefersDarkMode(new)
    a.lwz(3, kGoMenuOff, 2); a.li(4, kGoDarkItem); a.mr(5, 28);
    a.callTVector(impOff(82));             // CheckItem
    a.b("redraw");

    // Go -> Load Images: text-only browsing toggle + live checkmark
    a.label("act_loadimg");
    a.callTVector(impOff(84));             // WebLoadImages()
    a.li(28, 1);
    a.cmpwi(3, 0);
    a.beq("act_loadimg_set");
    a.li(28, 0);
    a.label("act_loadimg_set");
    a.mr(3, 28);
    a.callTVector(impOff(83));             // WebSetLoadImages(new)
    a.lwz(3, kGoMenuOff, 2); a.li(4, kGoImgItem); a.mr(5, 28);
    a.callTVector(impOff(82));             // CheckItem
    a.b("redraw");

    // Inline Find-in-Page actions
    a.label("act_find_open");
    a.li(3, 1);
    a.stw(3, kFindOpenOff, 2);
    a.cmpwi(24, 0);
    a.beq("find_research");
    a.li(24, 0);
    a.li(18, 0);
    a.li(3, 0); a.callTVector(impOff(51)); // WebSetUrlFocus(0) -> Find field takes keyboard focus
    a.label("find_research");
    a.lbz(5, kFindQueryOff, 2);
    a.addi(4, 2, static_cast<int16_t>(kFindQueryOff + 1));
    a.li(6, 0);
    a.stbx(6, 4, 5);                       // NUL-terminate query
    a.addi(3, 2, static_cast<int16_t>(kFindQueryOff + 1));
    a.callTVector(impOff(70));             // WebFindInPage(query) (empty query clears highlights)
    a.b("redraw");

    a.label("act_find_next");
    a.lwz(3, kFindOpenOff, 2);
    a.cmpwi(3, 0);
    a.beq("act_find_open");
    a.lbz(3, kFindQueryOff, 2);
    a.cmpwi(3, 0);
    a.beq("redraw");
    a.callTVector(impOff(71));             // WebFindNext()
    a.b("redraw");

    a.label("act_find_prev");
    a.lwz(3, kFindOpenOff, 2);
    a.cmpwi(3, 0);
    a.beq("act_find_open");
    a.lbz(3, kFindQueryOff, 2);
    a.cmpwi(3, 0);
    a.beq("redraw");
    a.callTVector(impOff(72));             // WebFindPrev()
    a.b("redraw");

    a.label("act_find_close");
    a.li(3, 0);
    a.stw(3, kFindOpenOff, 2);
    a.callTVector(impOff(73));             // WebFindClear()
    a.b("redraw");

    // Switch to tab index in r3
    a.label("switch_tab_r3");
    a.mr(29, 3);                 // r29 = target tab index
    a.lwz(28, kActiveTabOff, 2);
    a.cmpw(29, 28);
    a.beq("ev_loop");
    emitSyncActiveTab();
    a.stw(29, kActiveTabOff, 2);
    a.label("restore_active_tab");
    a.lwz(29, kActiveTabOff, 2);
    a.mulli(3, 29, kTabStride);
    a.addi(4, 2, kTabSlotsOff);
    a.add(30, 4, 3);             // r30 = &tabSlots[activeTab]
    a.mr(3, 30);                 // slot->urlC
    a.callTVector(impOff(36));   // WebNav(slot->urlC)
    a.lwz(3, 304, 30);           // slot->scrollY
    a.callTVector(impOff(64));   // WebSetScrollY(slot->scrollY)
    a.lwz(28, 308, 30);          // wantReader = slot->readerOn
    a.callTVector(impOff(60));   // curReader = WebIsReaderMode()
    a.cmpw(3, 28);
    a.beq("redraw");
    a.callTVector(impOff(59));   // WebToggleReader() to match tab's saved Reader state!
    a.b("redraw");

    // Close active tab (Cmd+W) or tab index in r3
    a.label("act_closetab");
    a.lwz(3, kActiveTabOff, 2);
    a.label("close_tab_r3");
    a.mr(29, 3);                 // r29 = delIdx
    a.lwz(17, kTabCountOff, 2);
    a.cmpwi(17, 1);
    a.ble("do_exit");            // Closing last tab exits cleanly!
    emitSyncActiveTab();
    // Shift slots [delIdx+1 .. tabCount-1] left by 1 slot via BlockMoveData!
    a.addi(28, 29, 1);           // nextIdx = delIdx + 1
    a.subf(5, 28, 17);           // trailingCount = tabCount - (delIdx + 1)
    a.cmpwi(5, 0);
    a.ble("close_tab_noshift");
    a.mulli(5, 5, kTabStride);   // byteCount
    a.mulli(3, 28, kTabStride);
    a.addi(6, 2, kTabSlotsOff);
    a.add(3, 6, 3);              // srcPtr = &tabSlots[delIdx + 1]
    a.mulli(4, 29, kTabStride);
    a.add(4, 6, 4);              // dstPtr = &tabSlots[delIdx]
    a.callTVector(impOff(66));   // BlockMoveData(src, dst, bytes)
    a.label("close_tab_noshift");
    a.addi(17, 17, -1);
    a.stw(17, kTabCountOff, 2);  // --tabCount
    a.lwz(28, kActiveTabOff, 2);
    a.cmpw(29, 28);
    a.bge("close_tab_clamp");
    a.addi(28, 28, -1);          // closed a tab to the left -> shift activeTab left
    a.label("close_tab_clamp");
    a.cmpw(28, 17);
    a.blt("close_tab_store");
    a.addi(28, 17, -1);
    a.label("close_tab_store");
    a.stw(28, kActiveTabOff, 2);
    a.b("restore_active_tab");

    a.label("key_up");   a.li(3, -36);    a.callTVector(impOff(41)); a.b("redraw");
    a.label("key_down"); a.li(3,  36);    a.callTVector(impOff(41)); a.b("redraw");
    a.label("key_pgup"); a.li(3, -180);   a.callTVector(impOff(41)); a.b("redraw");
    a.label("key_pgdn"); a.li(3,  180);   a.callTVector(impOff(41)); a.b("redraw");
    a.label("key_top");  a.li(3, -30000); a.callTVector(impOff(41)); a.b("redraw");
    a.label("key_end");  a.li(3,  30000); a.callTVector(impOff(41)); a.b("redraw");

    a.label("do_exit");
    a.callTVector(impOff(35)); // ExitToShell
    a.blr();

    if (!a.resolve()) return false;

    // 4. Assemble genuine Apple PEF ('Joy!peff', 'pwpc') binary container
    std::vector<uint8_t> codeRaw;
    codeRaw.reserve(a.code.size() * 4u);
    for (uint32_t w : a.code) pushPEFBE32(codeRaw, w);

    std::string strTbl;
    auto addLdrStr = [&](const std::string& s) -> uint32_t {
        uint32_t off = static_cast<uint32_t>(strTbl.size());
        strTbl.append(s);
        strTbl.push_back('\0');
        return off;
    };
    uint32_t libNameOff = addLdrStr("InterfaceLib");
    std::vector<uint32_t> symNameOffs;
    symNameOffs.reserve(imps.size());
    for (const auto& imp : imps) symNameOffs.push_back(addLdrStr(imp.name));

    // Relocations on section 1:
    //   0x4600: DSC2 (RelocTVector8, run=1) at +0 (main TVector)
    //   0x4A00 | (imps.size() - 1): SYMR (RelocImportRun) at +8..
    std::vector<uint16_t> relocs = {
        0x4600u,
        static_cast<uint16_t>(0x4A00u | ((imps.size() - 1u) & 0x01FFu))
    };

    uint32_t relocInstrOff = 56u + 24u + static_cast<uint32_t>(imps.size()) * 4u + 12u;
    uint32_t loaderStrOff  = relocInstrOff + static_cast<uint32_t>(relocs.size()) * 2u;

    std::vector<uint8_t> ldr;
    pushPEFBE32(ldr, 1u);                         // mainSection = 1
    pushPEFBE32(ldr, 0u);                         // mainOffset = 0
    pushPEFBE32(ldr, 0xFFFFFFFFu);                // initSection = -1
    pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, 0xFFFFFFFFu);                // termSection = -1
    pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, 1u);                         // importedLibraryCount = 1
    pushPEFBE32(ldr, static_cast<uint32_t>(imps.size()));
    pushPEFBE32(ldr, 1u);                         // relocSectionCount = 1
    pushPEFBE32(ldr, relocInstrOff);
    pushPEFBE32(ldr, loaderStrOff);
    pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u);

    // 1 Imported Library Entry (24 bytes)
    pushPEFBE32(ldr, libNameOff);
    pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, static_cast<uint32_t>(imps.size()));
    pushPEFBE32(ldr, 0u);
    ldr.push_back(0); ldr.push_back(0); pushPEFBE16(ldr, 0);

    // Import Symbol Table (4 bytes each)
    for (size_t i = 0; i < imps.size(); ++i) {
        pushPEFBE32(ldr, (static_cast<uint32_t>(imps[i].cls) << 24) | (symNameOffs[i] & 0x00FFFFFFu));
    }

    // Relocation Header for Section 1 (12 bytes)
    pushPEFBE16(ldr, 1u);
    pushPEFBE16(ldr, 0u);
    pushPEFBE32(ldr, static_cast<uint32_t>(relocs.size()));
    pushPEFBE32(ldr, 0u);

    for (uint16_t r : relocs) pushPEFBE16(ldr, r);
    ldr.insert(ldr.end(), strTbl.begin(), strTbl.end());

    uint32_t codeOff = 128u;
    uint32_t dataOff = codeOff + ((static_cast<uint32_t>(codeRaw.size()) + 15u) & ~15u);
    uint32_t ldrOff  = dataOff + ((static_cast<uint32_t>(data.size()) + 15u) & ~15u);

    outDataFork.clear();
    pushPEFBE32(outDataFork, PEFLoader::PEF_TAG1);
    pushPEFBE32(outDataFork, PEFLoader::PEF_TAG2);
    pushPEFBE32(outDataFork, PEFLoader::ARCH_PWPC);
    pushPEFBE32(outDataFork, 1u);
    pushPEFBE32(outDataFork, 0u); pushPEFBE32(outDataFork, 0u);
    pushPEFBE32(outDataFork, 0u); pushPEFBE32(outDataFork, 0u);
    pushPEFBE16(outDataFork, 3u); // sectionCount
    pushPEFBE16(outDataFork, 2u); // instSectionCount
    pushPEFBE32(outDataFork, 0u);

    auto pushSecHdr = [&](uint32_t sz, uint32_t off, uint8_t kind) {
        pushPEFBE32(outDataFork, 0xFFFFFFFFu);
        pushPEFBE32(outDataFork, 0u);
        pushPEFBE32(outDataFork, sz);
        pushPEFBE32(outDataFork, sz);
        pushPEFBE32(outDataFork, sz);
        pushPEFBE32(outDataFork, off);
        outDataFork.push_back(kind);
        outDataFork.push_back(1);
        outDataFork.push_back(4);
        outDataFork.push_back(0);
    };
    pushSecHdr(static_cast<uint32_t>(codeRaw.size()), codeOff, kPEFCodeSection);
    pushSecHdr(static_cast<uint32_t>(data.size()),    dataOff, kPEFUnpackedDataSection);
    pushSecHdr(static_cast<uint32_t>(ldr.size()),     ldrOff,  kPEFLoaderSection);

    outDataFork.resize(codeOff, 0);
    outDataFork.insert(outDataFork.end(), codeRaw.begin(), codeRaw.end());
    outDataFork.resize(dataOff, 0);
    outDataFork.insert(outDataFork.end(), data.begin(), data.end());
    outDataFork.resize(ldrOff, 0);
    outDataFork.insert(outDataFork.end(), ldr.begin(), ldr.end());

    // 5. Build Resource Fork: 'cfrg' ID 0 + 'HRES' ID 0 + 'SIZE' ID -1
    outRsrc = ResourceFork{};
    std::vector<uint8_t> cfrg;
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 1);
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0);
    pushPEFBE32(cfrg, 1); // memberCount = 1
    const std::string fragName = "MacWeb (PPC)";
    uint16_t memberSize = static_cast<uint16_t>((43u + fragName.size() + 3u) & ~3u);
    pushPEFBE32(cfrg, PEFLoader::ARCH_PWPC);
    pushPEFBE32(cfrg, 0);
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0);
    pushPEFBE32(cfrg, 65536u);
    pushPEFBE16(cfrg, 0);
    cfrg.push_back(1); // usage = kApplicationCFrag
    cfrg.push_back(1); // where = kDataForkCFragLocator
    pushPEFBE32(cfrg, 0u);
    pushPEFBE32(cfrg, static_cast<uint32_t>(outDataFork.size()));
    pushPEFBE32(cfrg, 0u);
    pushPEFBE16(cfrg, 0u); pushPEFBE16(cfrg, 0u);
    pushPEFBE16(cfrg, memberSize);
    cfrg.push_back(static_cast<uint8_t>(fragName.size()));
    cfrg.insert(cfrg.end(), fragName.begin(), fragName.end());
    while (cfrg.size() < 32u + memberSize) cfrg.push_back(0);

    outRsrc.addResource(fourCC("cfrg"), 0, cfrg, "MacWeb (PPC)");
    outRsrc.addResource(fourCC("HRES"), 0, {0x00, 0x01}, "HiRes");
    // SIZE -1: flags (acceptSuspendResume | is32BitCompatible | doesActivateOnFGSwitch = 0x5880), pref=4MB, min=2MB
    std::vector<uint8_t> sizeRes;
    pushPEFBE16(sizeRes, 0x5880u);
    pushPEFBE32(sizeRes, 4u * 1024u * 1024u);
    pushPEFBE32(sizeRes, 2u * 1024u * 1024u);
    outRsrc.addResource(fourCC("SIZE"), -1, sizeRes, "SIZE");

    return true;
}

// =========================================================================
// List Manager, PowerPC TextEdit & AppleEvents Helpers
// =========================================================================

PPCList* PPCToolbox::findList(uint32_t h) {
    for (auto& l : lists_) if (l.handle == h) return &l;
    return nullptr;
}

void PPCToolbox::syncListToRam(const PPCList& l) {
    if (!l.handle) return;
    uint32_t p = mem_.derefHandle(l.handle);
    if (!p) return;
    mem_.writeRect(p + 0u,  l.rView);
    mem_.write32  (p + 8u,  l.windowPtr);
    mem_.writePoint(p + 16u, l.cellSize);
    int visRows = std::max(1, l.rView.height() / std::max<int>(1, l.cellSize.v));
    int visCols = std::max(1, l.rView.width()  / std::max<int>(1, l.cellSize.h));
    MacRect vis = {
        static_cast<int16_t>(l.dataBounds.top + l.scrollRow),
        static_cast<int16_t>(l.dataBounds.left + l.scrollCol),
        static_cast<int16_t>(std::min<int>(l.dataBounds.bottom, l.dataBounds.top + l.scrollRow + visRows)),
        static_cast<int16_t>(std::min<int>(l.dataBounds.right,  l.dataBounds.left + l.scrollCol + visCols))
    };
    mem_.writeRect(p + 20u, vis);
    mem_.writeRect(p + 64u, l.dataBounds);
}

void PPCToolbox::drawListCell(const PPCList& l, int16_t row, int16_t col) {
    int relR = row - (l.dataBounds.top + l.scrollRow);
    int relC = col - (l.dataBounds.left + l.scrollCol);
    if (relR < 0 || relC < 0) return;
    int y = l.rView.top + relR * l.cellSize.v;
    int x = l.rView.left + relC * l.cellSize.h;
    if (y >= l.rView.bottom || x >= l.rView.right) return;

    MacRect cellR = {
        static_cast<int16_t>(std::max<int>(l.rView.top + 1, y)),
        static_cast<int16_t>(std::max<int>(l.rView.left + 1, x)),
        static_cast<int16_t>(std::min<int>(l.rView.bottom - 1, y + l.cellSize.v)),
        static_cast<int16_t>(std::min<int>(l.rView.right - 1,  x + l.cellSize.h))
    };
    if (cellR.empty()) return;

    uint32_t savedPort = currentPort_;
    GrafState savedSt = qd_.state();
    if (l.windowPtr) cqd_.syncQuickDrawFromPort(l.windowPtr);
    MacRect oldClip = qd_.state().clipRect;
    MacRect gClip = {
        static_cast<int16_t>(std::max<int>(oldClip.top,    cellR.top    + qd_.state().origin.v)),
        static_cast<int16_t>(std::max<int>(oldClip.left,   cellR.left   + qd_.state().origin.h)),
        static_cast<int16_t>(std::min<int>(oldClip.bottom, cellR.bottom + qd_.state().origin.v)),
        static_cast<int16_t>(std::min<int>(oldClip.right,  cellR.right  + qd_.state().origin.h))
    };
    qd_.setClipRect(gClip);

    auto sit = l.selected.find(packPoint({row, col}));
    bool isSel = (sit != l.selected.end() && sit->second);
    bool useBlue = qd_.colorMode() && !mem_.indexedColorMode();
    if (isSel && l.active) {
        if (useBlue) {
            qd_.fillRectRGB(cellR, {176, 210, 255});
            qd_.setForeColor({0, 0, 0});
        } else {
            qd_.fillRect(cellR, QuickDraw::PAT_BLACK);
            qd_.setForeColor({255, 255, 255});
        }
    } else {
        qd_.fillRect(cellR, QuickDraw::PAT_WHITE);
        qd_.setForeColor({0, 0, 0});
    }

    auto cit = l.cells.find(packPoint({row, col}));
    if (cit != l.cells.end() && !cit->second.empty()) {
        std::string s(reinterpret_cast<const char*>(cit->second.data()), cit->second.size());
        qd_.state().txMode = srcOr;
        qd_.drawStringAt(static_cast<int16_t>(cellR.left + 4),
                         static_cast<int16_t>(cellR.top + std::min<int>(l.cellSize.v - 3, 12)), s);
    }

    qd_.state() = savedSt;
    if (savedPort) cqd_.syncQuickDrawFromPort(savedPort);
    mem_.markDisplayDirty();
    if (mem_.indexedColorMode()) mem_.markVramDirty();
}

void PPCToolbox::drawList(const PPCList& l) {
    uint32_t savedPort = currentPort_;
    GrafState savedSt = qd_.state();
    if (l.windowPtr) cqd_.syncQuickDrawFromPort(l.windowPtr);
    qd_.penNormal();
    qd_.setForeColor({0, 0, 0});
    qd_.setBackColor({255, 255, 255});
    qd_.fillRect(l.rView, QuickDraw::PAT_WHITE);
    qd_.frameRect(l.rView);

    int visRows = std::max(1, l.rView.height() / std::max<int>(1, l.cellSize.v));
    int visCols = std::max(1, l.rView.width()  / std::max<int>(1, l.cellSize.h));
    for (int r = l.dataBounds.top + l.scrollRow;
         r < l.dataBounds.bottom && r < l.dataBounds.top + l.scrollRow + visRows + 1; ++r) {
        for (int c = l.dataBounds.left + l.scrollCol;
             c < l.dataBounds.right && c < l.dataBounds.left + l.scrollCol + visCols + 1; ++c) {
            drawListCell(l, static_cast<int16_t>(r), static_cast<int16_t>(c));
        }
    }
    if (l.hasVScroll) {
        MacRect sbR = {l.rView.top, l.rView.right, l.rView.bottom, static_cast<int16_t>(l.rView.right + 16)};
        int totalR = std::max(0, l.dataBounds.bottom - l.dataBounds.top);
        int maxR   = std::max(0, totalR - visRows);
        qd_.drawVScrollBar(sbR, l.scrollRow, maxR, visRows, l.active && maxR > 0);
    }
    if (l.hasHScroll) {
        MacRect sbR = {l.rView.bottom, l.rView.left, static_cast<int16_t>(l.rView.bottom + 16), l.rView.right};
        int totalC = std::max(0, l.dataBounds.right - l.dataBounds.left);
        int maxC   = std::max(0, totalC - visCols);
        qd_.drawHScrollBar(sbR, l.scrollCol, maxC, visCols, l.active && maxC > 0);
    }

    qd_.state() = savedSt;
    if (savedPort) cqd_.syncQuickDrawFromPort(savedPort);
    mem_.markDisplayDirty();
    if (mem_.indexedColorMode()) mem_.markVramDirty();
}

PPCTERec* PPCToolbox::findTE(uint32_t h) {
    for (auto& te : teRecs_) if (te.handle == h) return &te;
    return nullptr;
}

void PPCToolbox::teSyncToRam(PPCTERec& te) {
    if (te.hText) {
        mem_.setHandleSize(te.hText, static_cast<uint32_t>(te.text.size()));
        if (!te.text.empty()) {
            mem_.writeBytes(mem_.derefHandle(te.hText), te.text.data(), static_cast<uint32_t>(te.text.size()));
        }
    }
    if (!te.handle) return;
    uint32_t p = mem_.derefHandle(te.handle);
    if (!p) return;
    mem_.writeRect(p + 0u,  te.destRect);
    mem_.writeRect(p + 8u,  te.viewRect);
    mem_.write16  (p + 24u, static_cast<uint16_t>(te.lineHeight));
    mem_.write16  (p + 26u, static_cast<uint16_t>(te.fontAscent));
    mem_.write16  (p + 32u, static_cast<uint16_t>(te.selStart));
    mem_.write16  (p + 34u, static_cast<uint16_t>(te.selEnd));
    mem_.write16  (p + 36u, te.active ? 0xFFFFu : 0u);
    mem_.write16  (p + 46u, static_cast<uint16_t>(te.just));
    mem_.write16  (p + 60u, static_cast<uint16_t>(te.text.size()));
    mem_.write32  (p + 62u, te.hText);
    mem_.write16  (p + 74u, static_cast<uint16_t>(te.txFont));
    mem_.write8   (p + 76u, te.txFace);
    mem_.write16  (p + 80u, static_cast<uint16_t>(te.txSize));
    mem_.write32  (p + 82u, te.inPort);
    mem_.write16  (p + 94u, static_cast<uint16_t>(te.lineStarts.size()));
    if (!te.lineStarts.empty()) mem_.write16(p + 96u, static_cast<uint16_t>(te.lineStarts[0]));
}

// Styled TextEdit line metrics for one style run (bitmap glyphs + point-size driven leading)
static void teStyleRunMetrics(const PPCTERec::Style& s, int& height, int& ascent) {
    int baseH = std::max(12, BitmapFonts::lineHeight(s.font) + 2);
    int baseA = BitmapFonts::fontAscent(s.font);
    int sz = std::clamp<int>(s.size, 1, 127);
    height = std::max(baseH, sz + sz / 6);
    ascent = std::max(baseA, height - (baseH - baseA));
}

PPCTERec::Style PPCToolbox::teStyleAt(const PPCTERec& te, int32_t off) const {
    if (!te.styled) {
        PPCTERec::Style base;
        base.font = te.txFont; base.face = te.txFace; base.size = te.txSize; base.color = {0, 0, 0};
        return base;
    }
    if (te.charStyles.empty()) return te.nullStyle;
    off = std::clamp<int32_t>(off, 0, static_cast<int32_t>(te.charStyles.size()) - 1);
    return te.charStyles[static_cast<size_t>(off)];
}

int PPCToolbox::teCharWidth(const PPCTERec& te, int32_t off) {
    if (off < 0 || static_cast<size_t>(off) >= te.text.size()) return 0;
    uint8_t ch = static_cast<uint8_t>(te.text[static_cast<size_t>(off)]);
    if (!te.styled) return QuickDraw::styledCharWidth(te.txFont, ch, te.txFace);
    PPCTERec::Style st = teStyleAt(te, off);
    return QuickDraw::styledCharWidth(st.font, ch, st.face);
}

void PPCToolbox::teLineMetrics(const PPCTERec& te, size_t li, int& height, int& ascent) const {
    if (!te.styled) { height = te.lineHeight; ascent = te.fontAscent; return; }
    int32_t n  = static_cast<int32_t>(te.text.size());
    int32_t s0 = (li < te.lineStarts.size()) ? te.lineStarts[li] : n;
    int32_t s1 = (li + 1u < te.lineStarts.size()) ? te.lineStarts[li + 1u] : n;
    int maxA = 0, maxD = 0;
    auto acc = [&](const PPCTERec::Style& st) {
        int h = 0, a = 0;
        teStyleRunMetrics(st, h, a);
        maxA = std::max(maxA, a);
        maxD = std::max(maxD, h - a);
    };
    if (s1 <= s0) {
        bool caretHere = te.selStart == te.selEnd && te.selStart == s0;
        acc((te.hasNullStyle && caretHere) ? te.nullStyle : teStyleAt(te, s0 > 0 ? s0 - 1 : 0));
    } else {
        for (int32_t i = s0; i < s1; ++i) acc(teStyleAt(te, i));
    }
    height = maxA + maxD;
    ascent = maxA;
}

int PPCToolbox::teLineTop(const PPCTERec& te, size_t li) const {
    if (!te.styled) return te.destRect.top + static_cast<int>(li) * te.lineHeight;
    int top = te.destRect.top;
    for (size_t i = 0; i < li && i < te.lineStarts.size(); ++i) {
        int h = 0, a = 0;
        teLineMetrics(te, i, h, a);
        top += h;
    }
    return top;
}

void PPCToolbox::teCalText(PPCTERec& te) {
    if (te.styled && te.charStyles.size() != te.text.size()) te.charStyles.resize(te.text.size(), te.nullStyle);
    te.lineStarts.clear();
    te.lineStarts.push_back(0);
    int maxW = std::max(24, te.destRect.width() - 4);
    int32_t n = static_cast<int32_t>(te.text.size());
    int32_t i = 0;
    int curW = 0;
    int32_t lastSpace = -1;
    while (i < n) {
        char c = te.text[static_cast<size_t>(i)];
        if (c == '\r' || c == '\n') {
            ++i;
            te.lineStarts.push_back(i);
            curW = 0;
            lastSpace = -1;
            continue;
        }
        int cw = teCharWidth(te, i);
        if (c == ' ') lastSpace = i;
        if (curW + cw > maxW && curW > 0) {
            if (lastSpace >= te.lineStarts.back()) {
                i = lastSpace + 1;
            }
            te.lineStarts.push_back(i);
            curW = 0;
            lastSpace = -1;
            continue;
        }
        curW += cw;
        ++i;
    }
    if (te.styled && !te.lineStarts.empty()) {
        // TERec lineHeight/fontAscent reflect the first line for styled records
        int h = 0, a = 0;
        teLineMetrics(te, 0, h, a);
        te.lineHeight = static_cast<int16_t>(h);
        te.fontAscent = static_cast<int16_t>(a);
    }
    teSyncToRam(te);
}

int32_t PPCToolbox::tePointToOffset(const PPCTERec& te, MacPoint pt) {
    if (te.lineStarts.empty()) return 0;
    int lineIdx = 0;
    if (te.styled) {
        int top = te.destRect.top;
        int last = static_cast<int>(te.lineStarts.size()) - 1;
        while (lineIdx < last) {
            int h = 0, a = 0;
            teLineMetrics(te, static_cast<size_t>(lineIdx), h, a);
            if (pt.v < top + h) break;
            top += h;
            ++lineIdx;
        }
    } else {
        int lh = std::max<int>(1, te.lineHeight);
        lineIdx = std::clamp<int>((pt.v - te.destRect.top) / lh, 0, static_cast<int>(te.lineStarts.size()) - 1);
    }
    int32_t s0 = te.lineStarts[static_cast<size_t>(lineIdx)];
    int32_t s1 = (static_cast<size_t>(lineIdx + 1) < te.lineStarts.size())
                     ? te.lineStarts[static_cast<size_t>(lineIdx + 1)]
                     : static_cast<int32_t>(te.text.size());
    if (s1 > s0 && (te.text[static_cast<size_t>(s1 - 1)] == '\r' || te.text[static_cast<size_t>(s1 - 1)] == '\n')) --s1;
    int lineW = 0;
    for (int32_t off = s0; off < s1; ++off) lineW += teCharWidth(te, off);
    int x = te.destRect.left + 2;
    if (te.just == 1) x = te.destRect.left + std::max(0, (te.destRect.width() - lineW) / 2);
    else if (te.just == -1) x = te.destRect.right - 2 - lineW;

    for (int32_t off = s0; off < s1; ++off) {
        int cw = teCharWidth(te, off);
        if (pt.h < x + cw / 2) return off;
        x += cw;
    }
    return s1;
}

void PPCToolbox::teReplaceSelection(PPCTERec& te, const std::string& ins) {
    int32_t n = static_cast<int32_t>(te.text.size());
    int32_t s0 = std::clamp(te.selStart, 0, n);
    int32_t s1 = std::clamp(te.selEnd, s0, n);
    if (te.styled) {
        if (te.charStyles.size() != te.text.size()) te.charStyles.resize(te.text.size(), te.nullStyle);
        PPCTERec::Style st = te.hasNullStyle ? te.nullStyle
                           : (s0 > 0 ? te.charStyles[static_cast<size_t>(s0 - 1)]
                                     : (n > 0 ? te.charStyles[0] : te.nullStyle));
        if (ins.empty() && s1 > s0 && !te.hasNullStyle) {
            // Deleting a range: subsequent typing continues in the deleted run's style
            te.nullStyle = te.charStyles[static_cast<size_t>(s0)];
            te.hasNullStyle = true;
        } else if (!ins.empty()) {
            te.hasNullStyle = false;
        }
        te.charStyles.erase(te.charStyles.begin() + s0, te.charStyles.begin() + s1);
        te.charStyles.insert(te.charStyles.begin() + s0, ins.size(), st);
    }
    te.text.replace(static_cast<size_t>(s0), static_cast<size_t>(s1 - s0), ins);
    te.selStart = te.selEnd = te.anchor = s0 + static_cast<int32_t>(ins.size());
    teCalText(te);
}

void PPCToolbox::teDraw(PPCTERec& te, const MacRect* clipOverride) {
    uint32_t savedPort = currentPort_;
    GrafState savedSt = qd_.state();
    if (te.inPort) cqd_.syncQuickDrawFromPort(te.inPort);

    MacRect rClip = te.viewRect;
    if (clipOverride) {
        rClip.top    = std::max(rClip.top,    clipOverride->top);
        rClip.left   = std::max(rClip.left,   clipOverride->left);
        rClip.bottom = std::min(rClip.bottom, clipOverride->bottom);
        rClip.right  = std::min(rClip.right,  clipOverride->right);
    }
    if (rClip.empty()) {
        qd_.state() = savedSt;
        if (savedPort) cqd_.syncQuickDrawFromPort(savedPort);
        return;
    }

    MacRect curG = qd_.state().clipRect;
    MacRect gClip = {
        static_cast<int16_t>(std::max<int>(curG.top,    rClip.top    + qd_.state().origin.v)),
        static_cast<int16_t>(std::max<int>(curG.left,   rClip.left   + qd_.state().origin.h)),
        static_cast<int16_t>(std::min<int>(curG.bottom, rClip.bottom + qd_.state().origin.v)),
        static_cast<int16_t>(std::min<int>(curG.right,  rClip.right  + qd_.state().origin.h))
    };
    qd_.setClipRect(gClip);
    qd_.penNormal();
    qd_.setForeColor({0, 0, 0});
    qd_.setBackColor({255, 255, 255});
    qd_.fillRect(rClip, QuickDraw::PAT_WHITE);

    qd_.state().txFont = te.txFont;
    qd_.state().txFace = te.txFace;
    qd_.state().txSize = te.txSize;
    qd_.state().txMode = srcOr;

    bool useBlue = qd_.colorMode() && !mem_.indexedColorMode();
    if (te.styled) teDrawStyled(te, rClip);
    for (size_t li = 0; !te.styled && li < te.lineStarts.size(); ++li) {
        int32_t s0 = te.lineStarts[li];
        int32_t s1 = (li + 1u < te.lineStarts.size()) ? te.lineStarts[li + 1u] : static_cast<int32_t>(te.text.size());
        int32_t visEnd = s1;
        if (visEnd > s0 && (te.text[static_cast<size_t>(visEnd - 1)] == '\r' ||
                            te.text[static_cast<size_t>(visEnd - 1)] == '\n')) --visEnd;

        int lineTop = te.destRect.top + static_cast<int>(li) * te.lineHeight;
        if (lineTop + te.lineHeight < rClip.top) continue;
        if (lineTop >= rClip.bottom) break;

        std::string lineStr = te.text.substr(static_cast<size_t>(s0), static_cast<size_t>(visEnd - s0));
        int lineW = QuickDraw::styledStringWidth(te.txFont, lineStr, te.txFace);
        int x0 = te.destRect.left + 2;
        if (te.just == 1) x0 = te.destRect.left + std::max(0, (te.destRect.width() - lineW) / 2);
        else if (te.just == -1) x0 = te.destRect.right - 2 - lineW;

        // Selection highlight ribbon on this line
        if (te.selEnd > te.selStart && te.selStart < s1 && te.selEnd > s0) {
            int32_t h0 = std::max(te.selStart, s0);
            int32_t h1 = std::min(te.selEnd, visEnd);
            int hx0 = x0 + QuickDraw::styledStringWidth(te.txFont,
                           te.text.substr(static_cast<size_t>(s0), static_cast<size_t>(h0 - s0)), te.txFace);
            int hx1 = x0 + QuickDraw::styledStringWidth(te.txFont,
                           te.text.substr(static_cast<size_t>(s0), static_cast<size_t>(h1 - s0)), te.txFace);
            if (te.selEnd > visEnd) hx1 = std::max(hx1, hx0 + 4);
            MacRect hr = {static_cast<int16_t>(lineTop), static_cast<int16_t>(hx0),
                          static_cast<int16_t>(lineTop + te.lineHeight), static_cast<int16_t>(hx1)};
            if (useBlue) qd_.fillRectRGB(hr, {176, 210, 255});
            else         qd_.fillRect(hr, QuickDraw::PAT_BLACK);
        }

        // Draw line characters (flipping foreground to white over mono black highlight)
        if (!useBlue && te.selEnd > te.selStart && te.selStart < s1 && te.selEnd > s0) {
            int cx = x0;
            for (int32_t off = s0; off < visEnd; ++off) {
                bool inSel = (off >= te.selStart && off < te.selEnd);
                qd_.setForeColor(inSel ? RGBColor{255, 255, 255} : RGBColor{0, 0, 0});
                qd_.moveTo(static_cast<int16_t>(cx), static_cast<int16_t>(lineTop + te.fontAscent));
                uint8_t ch = static_cast<uint8_t>(te.text[static_cast<size_t>(off)]);
                qd_.drawChar(ch);
                cx += QuickDraw::styledCharWidth(te.txFont, ch, te.txFace);
            }
            qd_.setForeColor({0, 0, 0});
        } else {
            qd_.drawStringAt(static_cast<int16_t>(x0), static_cast<int16_t>(lineTop + te.fontAscent), lineStr);
        }

        // Blinking 1px caret when active and empty selection
        if (te.active && te.caretVisible && te.selStart == te.selEnd &&
            te.selStart >= s0 && (te.selStart <= visEnd || (li + 1u == te.lineStarts.size() && te.selStart == s1))) {
            int32_t clamped = std::clamp(te.selStart, s0, visEnd);
            int cx = x0 + QuickDraw::styledStringWidth(te.txFont,
                          te.text.substr(static_cast<size_t>(s0), static_cast<size_t>(clamped - s0)), te.txFace);
            qd_.moveTo(static_cast<int16_t>(cx), static_cast<int16_t>(lineTop + 1));
            qd_.lineTo(static_cast<int16_t>(cx), static_cast<int16_t>(lineTop + te.lineHeight - 1));
        }
    }

    qd_.state() = savedSt;
    if (savedPort) cqd_.syncQuickDrawFromPort(savedPort);
    mem_.markDisplayDirty();
    if (mem_.indexedColorMode()) mem_.markVramDirty();
}

void PPCToolbox::teDrawStyled(PPCTERec& te, const MacRect& rClip) {
    const bool useBlue = qd_.colorMode() && !mem_.indexedColorMode();
    const bool hasSel  = te.selEnd > te.selStart;
    const int32_t n    = static_cast<int32_t>(te.text.size());
    int lineTop = te.destRect.top;
    for (size_t li = 0; li < te.lineStarts.size(); ++li) {
        int lh = 0, la = 0;
        teLineMetrics(te, li, lh, la);
        const int top = lineTop;
        lineTop += lh;
        if (top + lh < rClip.top) continue;
        if (top >= rClip.bottom) break;

        int32_t s0 = te.lineStarts[li];
        int32_t s1 = (li + 1u < te.lineStarts.size()) ? te.lineStarts[li + 1u] : n;
        int32_t visEnd = s1;
        if (visEnd > s0 && (te.text[static_cast<size_t>(visEnd - 1)] == '\r' ||
                            te.text[static_cast<size_t>(visEnd - 1)] == '\n')) --visEnd;
        int lineW = 0;
        for (int32_t off = s0; off < visEnd; ++off) lineW += teCharWidth(te, off);
        int x0 = te.destRect.left + 2;
        if (te.just == 1) x0 = te.destRect.left + std::max(0, (te.destRect.width() - lineW) / 2);
        else if (te.just == -1) x0 = te.destRect.right - 2 - lineW;

        auto xAt = [&](int32_t off) {
            int x = x0;
            for (int32_t i = s0; i < off && i < visEnd; ++i) x += teCharWidth(te, i);
            return x;
        };

        // Selection ribbon spans the full (tallest-run) line height
        if (hasSel && te.selStart < s1 && te.selEnd > s0) {
            int hx0 = xAt(std::max(te.selStart, s0));
            int hx1 = xAt(std::min(te.selEnd, visEnd));
            if (te.selEnd > visEnd) hx1 = std::max(hx1, hx0 + 4);
            MacRect hr = {static_cast<int16_t>(top), static_cast<int16_t>(hx0),
                          static_cast<int16_t>(top + lh), static_cast<int16_t>(hx1)};
            if (useBlue) qd_.fillRectRGB(hr, {176, 210, 255});
            else         qd_.fillRect(hr, QuickDraw::PAT_BLACK);
        }

        // Per-character font / face / size / color runs on a shared baseline
        int cx = x0;
        for (int32_t off = s0; off < visEnd; ++off) {
            PPCTERec::Style st = teStyleAt(te, off);
            qd_.state().txFont = st.font;
            qd_.state().txFace = st.face;
            qd_.state().txSize = st.size;
            bool inSel = hasSel && off >= te.selStart && off < te.selEnd;
            qd_.setForeColor((inSel && !useBlue) ? RGBColor{255, 255, 255} : st.color);
            qd_.moveTo(static_cast<int16_t>(cx), static_cast<int16_t>(top + la));
            qd_.drawChar(static_cast<uint8_t>(te.text[static_cast<size_t>(off)]));
            cx += teCharWidth(te, off);
        }
        qd_.setForeColor({0, 0, 0});

        if (te.active && te.caretVisible && !hasSel &&
            te.selStart >= s0 && (te.selStart <= visEnd || (li + 1u == te.lineStarts.size() && te.selStart == s1))) {
            int caretX = xAt(std::clamp(te.selStart, s0, visEnd));
            qd_.moveTo(static_cast<int16_t>(caretX), static_cast<int16_t>(top + 1));
            qd_.lineTo(static_cast<int16_t>(caretX), static_cast<int16_t>(top + lh - 1));
        }
    }
}

// ---- Pop-Up Menu CDEF (popupMenuProc 1008..1023) ----

static MacRect popupControlBox(const PPCControl& c) {
    int titleW = std::max<int>(0, c.popupTitleWidth);
    int left = std::min<int>(c.rect.left + titleW, c.rect.right - 24);
    int bottom = std::min<int>(c.rect.bottom, c.rect.top + 20);
    return {c.rect.top, static_cast<int16_t>(left), static_cast<int16_t>(bottom - 1),
            static_cast<int16_t>(c.rect.right - 1)};
}

void PPCToolbox::drawPopupControl(const PPCControl& c) {
    const PPCMenu* m = nullptr;
    for (const auto& mm : menus_) if (mm.handle == c.popupMenuH) { m = &mm; break; }
    GrafState saved = qd_.state();
    qd_.penNormal();
    qd_.setBackColor({255, 255, 255});
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txFace = 0;
    qd_.state().txSize = 12;
    qd_.state().txMode = srcOr;
    const bool dimmed = !c.active || c.hilite == 255;
    const RGBColor ink = dimmed ? RGBColor{136, 136, 136} : RGBColor{0, 0, 0};
    MacRect box = popupControlBox(c);
    // Title column (left), erased first so value changes never leave residue
    qd_.fillRect(c.rect, QuickDraw::PAT_WHITE);
    int baseY = box.top + std::max(12, (box.height() + 9) / 2);
    if (!c.title.empty() && box.left > c.rect.left + 4) {
        std::string t = c.title;
        while (!t.empty() && BitmapFonts::stringWidth(FONT_CHICAGO, t, 0) > box.left - c.rect.left - 6) t.pop_back();
        qd_.setForeColor(ink);
        qd_.drawStringAt(static_cast<int16_t>(c.rect.left + 2), static_cast<int16_t>(baseY), t);
    }
    // Shadowed box: 1px frame + 1px right/bottom drop shadow
    qd_.setForeColor({0, 0, 0});
    qd_.fillRect({static_cast<int16_t>(box.top + 3), box.right, static_cast<int16_t>(box.bottom + 1),
                  static_cast<int16_t>(box.right + 1)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({box.bottom, static_cast<int16_t>(box.left + 3), static_cast<int16_t>(box.bottom + 1),
                  static_cast<int16_t>(box.right + 1)}, QuickDraw::PAT_BLACK);
    qd_.setForeColor(ink);
    qd_.frameRect(box);
    // Current item text, truncated with an ellipsis to clear the down-arrow
    std::string itemText;
    if (m && c.value >= 1 && static_cast<size_t>(c.value) <= m->items.size()) itemText = m->items[static_cast<size_t>(c.value - 1)].text;
    int textMax = std::max(0, box.width() - 30);
    if (BitmapFonts::stringWidth(FONT_CHICAGO, itemText, 0) > textMax) {
        while (!itemText.empty() && BitmapFonts::stringWidth(FONT_CHICAGO, itemText + "...", 0) > textMax) itemText.pop_back();
        itemText += "...";
    }
    qd_.drawStringAt(static_cast<int16_t>(box.left + 8), static_cast<int16_t>(baseY), itemText);
    // Down-pointing triangle (11 wide x 6 tall) at the right edge
    int triL = box.right - 18, triT = box.top + std::max(3, (box.height() - 6) / 2);
    for (int r = 0; r < 6; ++r) {
        qd_.fillRect({static_cast<int16_t>(triT + r), static_cast<int16_t>(triL + r),
                      static_cast<int16_t>(triT + r + 1), static_cast<int16_t>(triL + 11 - r)},
                     QuickDraw::PAT_BLACK);
    }
    if (c.hilite != 0 && c.hilite != 255) qd_.invertRect(box);
    qd_.state() = saved;
}

void PPCToolbox::trackPopupControl(PPCControl& c, uint32_t ctlH) {
    PPCMenu* m = findMenuByHandle(c.popupMenuH);
    if (!m || m->items.empty()) { retI16(0); return; }
    if (!menuTrack_.active) {
        MacRect box = popupControlBox(c);
        int gl = box.left, gt = box.top;
        if (PPCWindow* w = findWindow(c.windowPtr)) { gl += w->contentRect.left; gt += w->contentRect.top; }
        int cur = std::clamp<int>(c.value, 1, static_cast<int>(m->items.size()));
        menuTrack_.active     = true;
        menuTrack_.isPopup    = true;
        menuTrack_.openMenuH  = c.popupMenuH;
        menuTrack_.openMenuID = m->menuID;
        // Current item row sits directly over the control's box
        menuTrack_.popupRect  = computeDropdownRect(*m, static_cast<int16_t>(gl),
                                                    static_cast<int16_t>(gt - 1 - (cur - 1) * 16));
        menuTrack_.hoverItem  = -1;
        MacRect saveBox = {menuTrack_.popupRect.top, menuTrack_.popupRect.left,
                           static_cast<int16_t>(menuTrack_.popupRect.bottom + 3),
                           static_cast<int16_t>(menuTrack_.popupRect.right + 3)};
        saveScreenRect(saveBox, menuTrack_.savedRect, menuTrack_.savedPixels, menuTrack_.savedBits1);
    }
    int hover = hitTestMenuItem(*m, menuTrack_.popupRect, mousePos_);
    if (mouseBtnDown_) {
        if (hover != menuTrack_.hoverItem) {
            menuTrack_.hoverItem = hover;
            drawMenuDropdown(*m, menuTrack_.popupRect, hover);
        }
        cpu_.pc -= 4u;
        cpu_.yieldRequested = true;
        return;
    }
    restoreScreenRect(menuTrack_.savedRect, menuTrack_.savedPixels, menuTrack_.savedBits1);
    menuTrack_ = MenuTrackState{};
    for (auto it = events_.begin(); it != events_.end(); ++it) {
        if (it->what == 2u) { events_.erase(it); break; }
    }
    if (hover > 0) {
        if (PPCControl* cc = findControlByHandle(ctlH)) {
            cc->value = static_cast<int16_t>(hover);
            syncControlRecordToRam(*cc);
            drawControl(*cc);
        }
        retI16(2); // kControlMenuPart
    } else {
        retI16(0);
    }
}

uint32_t PPCToolbox::allocAEDesc(const PPCAppleEventDesc& desc, uint32_t descStructPtr) {
    uint32_t sz = std::max<uint32_t>(4u, static_cast<uint32_t>(desc.data.size()));
    uint32_t h = mem_.newHandle(sz, true);
    if (h && !desc.data.empty()) {
        mem_.writeBytes(mem_.derefHandle(h), desc.data.data(), static_cast<uint32_t>(desc.data.size()));
    }
    if (descStructPtr) {
        mem_.write32(descStructPtr + 0u, desc.descType);
        mem_.write32(descStructPtr + 4u, h);
    }
    if (h) aeDescs_[h] = desc;
    return h;
}

// =========================================================================
// Built-in Native 32-bit Big-Endian PowerPC FPU Showcase: Mandelbrot (PPC)!
// =========================================================================
bool buildMandelbrotPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    struct Imp { const char* name; uint8_t cls; };
    const std::vector<Imp> imps = {
        {"InitGraf",         kPEFTVectorSymbol}, // 0
        {"InitFonts",        kPEFTVectorSymbol}, // 1
        {"InitWindows",      kPEFTVectorSymbol}, // 2
        {"InitMenus",        kPEFTVectorSymbol}, // 3
        {"InitCursor",       kPEFTVectorSymbol}, // 4
        {"NewMenu",          kPEFTVectorSymbol}, // 5
        {"AppendMenu",       kPEFTVectorSymbol}, // 6
        {"InsertMenu",       kPEFTVectorSymbol}, // 7
        {"DrawMenuBar",      kPEFTVectorSymbol}, // 8
        {"MenuSelect",       kPEFTVectorSymbol}, // 9
        {"MenuKey",          kPEFTVectorSymbol}, // 10
        {"HiliteMenu",       kPEFTVectorSymbol}, // 11
        {"NewCWindow",       kPEFTVectorSymbol}, // 12
        {"SetPort",          kPEFTVectorSymbol}, // 13
        {"SetRect",          kPEFTVectorSymbol}, // 14
        {"EraseRect",        kPEFTVectorSymbol}, // 15
        {"FrameRoundRect",   kPEFTVectorSymbol}, // 16
        {"MoveTo",           kPEFTVectorSymbol}, // 17
        {"LineTo",           kPEFTVectorSymbol}, // 18
        {"TextFont",         kPEFTVectorSymbol}, // 19
        {"TextSize",         kPEFTVectorSymbol}, // 20
        {"DrawString",       kPEFTVectorSymbol}, // 21
        {"WaitNextEvent",    kPEFTVectorSymbol}, // 22
        {"BeginUpdate",      kPEFTVectorSymbol}, // 23
        {"EndUpdate",        kPEFTVectorSymbol}, // 24
        {"FindWindow",       kPEFTVectorSymbol}, // 25
        {"GlobalToLocal",    kPEFTVectorSymbol}, // 26
        {"DragWindow",       kPEFTVectorSymbol}, // 27
        {"TrackGoAway",      kPEFTVectorSymbol}, // 28
        {"TrackBox",         kPEFTVectorSymbol}, // 29
        {"ZoomWindow",       kPEFTVectorSymbol}, // 30
        {"ExitToShell",      kPEFTVectorSymbol}, // 31
        {"NewHandle",        kPEFTVectorSymbol}, // 32
        {"BlockMove",        kPEFTVectorSymbol}, // 33
        {"NewGWorld",        kPEFTVectorSymbol}, // 34
        {"GetGWorldPixMap",  kPEFTVectorSymbol}, // 35
        {"GetPixBaseAddr",   kPEFTVectorSymbol}, // 36
        {"CopyBits",         kPEFTVectorSymbol}, // 37
        {"Microseconds",     kPEFTVectorSymbol}, // 38
        {"sprintf",          kPEFTVectorSymbol}, // 39
        {"strlen",           kPEFTVectorSymbol}, // 40
        {"qd",               kPEFDataSymbol},    // 41
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    // Fractal internal resolution: 320x240 (4:3), scaled crisply into 640x480+ window via CopyBits!
    constexpr int16_t kFracW = 320;
    constexpr int16_t kFracH = 240;
    constexpr int16_t kHudH  = 28;

    // Data Section Layout (RTOC = r2)
    constexpr int16_t kCurCxOff    = 200; // double: center X (-0.5)
    constexpr int16_t kCurCyOff    = 208; // double: center Y (0.0)
    constexpr int16_t kCurScaleOff = 216; // double: width in complex plane (3.2)
    constexpr int16_t kInitCxOff   = 224;
    constexpr int16_t kInitCyOff   = 232;
    constexpr int16_t kInitScOff   = 240;
    constexpr int16_t kFourOff     = 248; // 4.0
    constexpr int16_t kTwoOff      = 256; // 2.0
    constexpr int16_t kHalfOff     = 264; // 0.5
    constexpr int16_t kZeroOff     = 272; // 0.0
    constexpr int16_t kAspectOff   = 280; // 0.75
    constexpr int16_t kInvWOff     = 288; // 1.0 / 320.0
    constexpr int16_t kInvHOff     = 296; // 1.0 / 240.0
    constexpr int16_t kIntBiasOff  = 304; // 0x4330000080000000 (2^52 + 2^31)
    constexpr int16_t kIntTmpOff   = 312; // 8-byte int->double conversion slot
    constexpr int16_t kEvtOff      = 320; // EventRecord (16B)
    constexpr int16_t kSrcRectOff  = 336; // Rect (8B)
    constexpr int16_t kDstRectOff  = 344; // Rect (8B)
    constexpr int16_t kPtOff       = 352; // Point (4B)
    constexpr int16_t kHitWinOff   = 356; // WindowPtr (4B)
    constexpr int16_t kGwOutOff    = 360; // GWorldPtr (4B)
    constexpr int16_t kT0Off       = 368; // UnsignedWide (8B)
    constexpr int16_t kT1Off       = 376; // UnsignedWide (8B)
    constexpr int16_t kClutsOff    = 384; // 4 x CTabHandle (16B)
    constexpr int16_t kHudBufOff   = 416; // 128B Pascal string buffer
    constexpr int16_t kJuliaOff    = 544; // word: 0 = Mandelbrot, 1 = Julia set
    constexpr int16_t kCycleOff    = 548; // word: palette color cycling animation on/off
    constexpr int16_t kJrOff       = 552; // double: Julia c (real)
    constexpr int16_t kJiOff       = 560; // double: Julia c (imag)
    constexpr int16_t kJInitCxOff  = 568; // double: Julia default center X (0.0)
    constexpr int16_t kJInitScOff  = 576; // double: Julia default width (3.0)
    constexpr int16_t kTmpEntryOff = 584; // 8B ColorSpec scratch for palette rotation
    constexpr int16_t kStatusH     = 20;  // bottom status bar (zoom / center / timing)

    std::vector<uint8_t> data(592, 0);
    auto putDouble = [&](int16_t off, double v) {
        uint64_t b = 0; std::memcpy(&b, &v, 8);
        for (int i = 0; i < 8; ++i) {
            data[static_cast<size_t>(off + i)] = static_cast<uint8_t>((b >> (56 - i * 8)) & 0xFFu);
        }
    };
    putDouble(kCurCxOff,    -0.5);
    putDouble(kCurCyOff,     0.0);
    putDouble(kCurScaleOff,  3.2);
    putDouble(kInitCxOff,   -0.5);
    putDouble(kInitCyOff,    0.0);
    putDouble(kInitScOff,    3.2);
    putDouble(kFourOff,      4.0);
    putDouble(kTwoOff,       2.0);
    putDouble(kHalfOff,      0.5);
    putDouble(kZeroOff,      0.0);
    putDouble(kAspectOff,    0.75);
    putDouble(kInvWOff,      1.0 / static_cast<double>(kFracW));
    putDouble(kInvHOff,      1.0 / static_cast<double>(kFracH));
    putDouble(kJrOff,       -0.8);
    putDouble(kJiOff,        0.156);
    putDouble(kJInitCxOff,   0.0);
    putDouble(kJInitScOff,   3.0);
    {
        uint64_t biasBits = 0x4330000080000000ULL;
        for (int i = 0; i < 8; ++i) {
            data[static_cast<size_t>(kIntBiasOff + i)] = static_cast<uint8_t>((biasBits >> (56 - i * 8)) & 0xFFu);
        }
    }

    auto addPStr = [&](const std::string& s) -> int16_t {
        int16_t off = static_cast<int16_t>(data.size());
        size_t n = std::min<size_t>(s.size(), 255);
        data.push_back(static_cast<uint8_t>(n));
        data.insert(data.end(), s.begin(), s.begin() + static_cast<ptrdiff_t>(n));
        data.push_back(0);
        while (data.size() & 3u) data.push_back(0);
        return off;
    };
    auto addCStr = [&](const std::string& s) -> int16_t {
        int16_t off = static_cast<int16_t>(data.size());
        data.insert(data.end(), s.begin(), s.end());
        data.push_back(0);
        while (data.size() & 3u) data.push_back(0);
        return off;
    };

    int16_t sTitle    = addPStr("Mandelbrot (PowerPC IEEE-754 FPU Showcase)");
    int16_t sMApple   = addPStr("\x14");
    int16_t sMAppleIt = addPStr("About Mandelbrot (PPC)...");
    int16_t sMFile    = addPStr("File");
    int16_t sMFileIt  = addPStr("Reset View/R;-;Quit/Q");
    int16_t sMView    = addPStr("View");
    int16_t sMViewIt  = addPStr("Cycle Palette/P;Zoom Out/-;Julia Set/J;Color Cycling/C");
    int16_t sBPal     = addPStr("Palette (P)");
    int16_t sBReset   = addPStr("Reset (R)");
    int16_t sBOut     = addPStr("Zoom Out (-)");
    int16_t sBJuliaOn = addPStr("Julia: On");
    int16_t sBJuliaOff= addPStr("Julia: Off");
    int16_t sBCycOn   = addPStr("Cycle: On");
    int16_t sBCycOff  = addPStr("Cycle: Off");
    int16_t cFmt      = addCStr("%s | %s%s | Zoom %dx | %dms (%d FPS) | Center %.6f, %+.6fi | Click:Zoom In  Shift-Click:Zoom Out");
    int16_t cModeM    = addCStr("Mandelbrot z^2+c");
    int16_t cModeJ    = addCStr("Julia c=-0.8+0.156i");
    int16_t cCycling  = addCStr(" (cycling)");
    int16_t cEmpty    = addCStr("");
    int16_t cPal0     = addCStr("Electric");
    int16_t cPal1     = addCStr("Solar Fire");
    int16_t cPal2     = addCStr("Emerald");
    int16_t cPal3     = addCStr("Rainbow");

    // Append 4 complete 256-entry Mac ColorTables (2056 bytes each = 8224 bytes)
    while (data.size() & 7u) data.push_back(0);
    int16_t clutDataOff[4] = {};
    for (int pIdx = 0; pIdx < 4; ++pIdx) {
        clutDataOff[pIdx] = static_cast<int16_t>(data.size());
        pushPEFBE32(data, static_cast<uint32_t>(0x00001100u + pIdx)); // unique ctSeed
        pushPEFBE16(data, 0u);   // ctFlags
        pushPEFBE16(data, 255u); // ctSize (256 entries)
        for (int i = 0; i < 256; ++i) {
            uint8_t r = 0, g = 0, b = 0;
            if (i > 0) {
                double t = static_cast<double>(i) / 255.0;
                double pi2 = 6.283185307179586;
                if (pIdx == 0) { // Electric Ultra-Fractal Blue -> Cyan -> Gold -> White
                    r = static_cast<uint8_t>(std::clamp(255.0 * (0.5 + 0.5 * std::cos(pi2 * (t * 1.4 + 0.62))), 0.0, 255.0));
                    g = static_cast<uint8_t>(std::clamp(255.0 * (0.5 + 0.5 * std::cos(pi2 * (t * 1.4 + 0.78))), 0.0, 255.0));
                    b = static_cast<uint8_t>(std::clamp(255.0 * (0.5 + 0.5 * std::cos(pi2 * (t * 1.4 + 0.96))), 0.0, 255.0));
                } else if (pIdx == 1) { // Solar Fire: Black -> Crimson -> Orange -> Gold -> White
                    r = static_cast<uint8_t>(std::clamp(255.0 * std::min(1.0, t * 2.6), 0.0, 255.0));
                    g = static_cast<uint8_t>(std::clamp(255.0 * std::max(0.0, (t - 0.28) * 1.8), 0.0, 255.0));
                    b = static_cast<uint8_t>(std::clamp(255.0 * std::max(0.0, (t - 0.68) * 3.1), 0.0, 255.0));
                } else if (pIdx == 2) { // Emerald & Cyan Aurora
                    r = static_cast<uint8_t>(std::clamp(255.0 * std::max(0.0, (t - 0.55) * 2.1), 0.0, 255.0));
                    g = static_cast<uint8_t>(std::clamp(255.0 * (0.15 + 0.85 * std::sin(t * 3.14159265 * 0.85)), 0.0, 255.0));
                    b = static_cast<uint8_t>(std::clamp(255.0 * (0.25 + 0.75 * std::sin(t * 3.14159265 * 0.65 + 0.3)), 0.0, 255.0));
                } else { // Classic Macintosh Rainbow Spectrum
                    r = static_cast<uint8_t>(std::clamp(255.0 * (0.5 + 0.5 * std::sin(pi2 * t + 0.0)), 0.0, 255.0));
                    g = static_cast<uint8_t>(std::clamp(255.0 * (0.5 + 0.5 * std::sin(pi2 * t + 2.094)), 0.0, 255.0));
                    b = static_cast<uint8_t>(std::clamp(255.0 * (0.5 + 0.5 * std::sin(pi2 * t + 4.188)), 0.0, 255.0));
                }
            }
            pushPEFBE16(data, static_cast<uint16_t>(i));
            pushPEFBE16(data, static_cast<uint16_t>(r * 257u));
            pushPEFBE16(data, static_cast<uint16_t>(g * 257u));
            pushPEFBE16(data, static_cast<uint16_t>(b * 257u));
        }
    }

    // Emit genuine 32-bit Big-Endian PowerPC FPU code!
    // Non-volatile register map:
    //   r20 = winPtr, r21 = winW, r22 = winH, r23 = qdBase
    //   r24 = gwPtr,  r25 = gwPixMapH, r26 = pixBaseAddr
    //   r27 = palIdx (0..3), r28 = zoomFactor (1,2,4,...)
    PPCAsm a;
    a.mflr(0);
    a.stw(0, 8, 1);
    a.stwu(1, -128, 1);

    a.lwz(23, impOff(41), 2); // qdBase
    a.addi(3, 23, 202);
    a.callTVector(impOff(0)); // InitGraf
    a.callTVector(impOff(1)); // InitFonts
    a.callTVector(impOff(2)); // InitWindows
    a.callTVector(impOff(3)); // InitMenus
    a.callTVector(impOff(4)); // InitCursor

    auto addMenu = [&](int16_t id, int16_t titleOff, int16_t itemsOff) {
        a.li(3, id); a.addi(4, 2, titleOff); a.callTVector(impOff(5));
        a.mr(29, 3);
        a.addi(4, 2, itemsOff); a.callTVector(impOff(6));
        a.mr(3, 29); a.li(4, 0); a.callTVector(impOff(7));
    };
    addMenu(128, sMApple, sMAppleIt);
    addMenu(129, sMFile,  sMFileIt);
    addMenu(130, sMView,  sMViewIt);
    a.callTVector(impOff(8)); // DrawMenuBar

    // Allocate 4 CTabHandles & copy our 4 smooth 256-entry ColorTables into Mac heap
    for (int pIdx = 0; pIdx < 4; ++pIdx) {
        a.li(3, 2056);
        a.callTVector(impOff(32)); // NewHandle(2056) -> r3 = h
        a.stw(3, static_cast<int16_t>(kClutsOff + pIdx * 4), 2);
        a.lwz(4, 0, 3);            // *h (master ptr)
        a.addi(3, 2, clutDataOff[pIdx]);
        a.li(5, 2056);
        a.callTVector(impOff(33)); // BlockMove(src, dst, 2056)
    }

    // Create 8-bit 320x240 offscreen GWorld with Palette 0
    a.addi(3, 2, kSrcRectOff); a.li(4, 0); a.li(5, 0); a.li(6, kFracW); a.li(7, kFracH);
    a.callTVector(impOff(14)); // SetRect(&srcRect, 0, 0, 320, 240)
    a.addi(3, 2, kGwOutOff);
    a.li(4, 8);
    a.addi(5, 2, kSrcRectOff);
    a.lwz(6, kClutsOff, 2);
    a.li(7, 0);
    a.li(8, 0);
    a.callTVector(impOff(34)); // NewGWorld(&gw, 8, &srcRect, clut0, 0, 0)
    a.lwz(24, kGwOutOff, 2);
    a.mr(3, 24); a.callTVector(impOff(35)); // GetGWorldPixMap -> r25
    a.mr(25, 3);
    a.mr(3, 25); a.callTVector(impOff(36)); // GetPixBaseAddr -> r26
    a.mr(26, 3);

    // Compute window size from screenBits.bounds (fits 640x480 OR 1024x684 cleanly!)
    a.lha(29, 92, 23); // screenW
    a.lha(30, 90, 23); // screenH
    a.addi(21, 29, -40); // winW
    a.addi(22, 30, -64); // winH
    a.cmpwi(21, 640); a.ble("w_ok"); a.li(21, 640); a.label("w_ok");
    a.cmpwi(22, 508); a.ble("h_ok"); a.li(22, 508); a.label("h_ok");

    // Center horizontally: left = (screenW - winW)/2, top = 46
    a.subf(3, 21, 29);
    a.srwi(3, 3, 1); // r3 = left
    a.add(6, 3, 21); // r6 = right
    a.addi(7, 22, 46); // r7 = bottom
    a.mr(4, 3);
    a.li(5, 46);
    a.addi(3, 2, kDstRectOff);
    a.callTVector(impOff(14)); // SetRect

    a.li(3, 0); a.addi(4, 2, kDstRectOff); a.addi(5, 2, sTitle);
    a.li(6, 1); a.li(7, 8); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(12)); // NewCWindow -> r20
    a.mr(20, 3);
    a.callTVector(impOff(13)); // SetPort(winPtr)

    a.li(27, 0); // palIdx = 0 (Electric)
    a.li(28, 1); // zoomFactor = 1

    // =========================================================================
    // COMPUTE MANDELBROT FRACTAL USING GENUINE IEEE-754 PPC FPU INSTRUCTIONS!
    // =========================================================================
    a.label("compute_fractal");
    a.addi(3, 2, kT0Off); a.callTVector(impOff(38)); // Microseconds(&t0)

    // Load IEEE-754 FPU constants:
    //   f1 = curScale, f2 = 2.0, f3 = 0.5, f4 = 4.0, f5 = 0.0
    //   f14 = dx = curScale / 320.0
    //   f15 = dy = (curScale * 0.75) / 240.0
    //   f16 = xMin = curCx - curScale * 0.5
    //   f17 = yMin = curCy - (curScale * 0.75) * 0.5
    a.lfd(1,  kCurScaleOff, 2);
    a.lfd(2,  kTwoOff,      2);
    a.lfd(3,  kHalfOff,     2);
    a.lfd(4,  kFourOff,     2);
    a.lfd(5,  kZeroOff,     2);
    a.lfd(18, kInvWOff,     2);
    a.lfd(19, kInvHOff,     2);
    a.lfd(20, kAspectOff,   2);
    a.lfd(21, kCurCxOff,    2);
    a.lfd(22, kCurCyOff,    2);

    a.fmul(14, 1, 18);   // f14 = dx = scale * (1/320)
    a.fmul(23, 1, 20);   // f23 = scaleY = scale * 0.75
    a.fmul(15, 23, 19);  // f15 = dy = scaleY * (1/240)
    a.fmul(24, 1, 3);    // halfW = scale * 0.5
    a.fsub(16, 21, 24);  // f16 = xMin = curCx - halfW
    a.fmul(24, 23, 3);   // halfH = scaleY * 0.5
    a.fsub(17, 22, 24);  // f17 = yMin = curCy - halfH

    // Outer loop: r5 = py (0..239), f7 = cy, r6 = dstPtr (starts at pixBaseAddr)
    // r12 = Julia flag; f24/f25 = additive c (pixel for Mandelbrot, constant for Julia); f26/f27 = Julia c
    a.lwz(12, kJuliaOff, 2);
    a.lfd(26, kJrOff, 2);
    a.lfd(27, kJiOff, 2);
    a.mr(6, 26);         // r6 = pixBaseAddr
    a.fmr(7, 17);        // f7 = cy = yMin
    a.li(5, kFracH);     // row counter = 240

    a.label("row_loop");
    a.fmr(6, 16);        // f6 = cx = xMin
    a.li(7, kFracW);     // col counter = 320

    a.label("col_loop");
    // Mandelbrot: z0 = 0, c = pixel   |   Julia: z0 = pixel, c = constant (f26, f27)
    a.cmpwi(12, 0);
    a.beq("mand_init");
    a.fmr(8, 6); a.fmr(9, 7); a.fmr(24, 26); a.fmr(25, 27);
    a.b("iter_init");
    a.label("mand_init");
    a.fmr(8, 5);         // zx = 0.0
    a.fmr(9, 5);         // zy = 0.0
    a.fmr(24, 6); a.fmr(25, 7);
    a.label("iter_init");
    a.li(8, 64);
    a.mtctr(8);
    a.li(9, 0);          // iter = 0

    a.label("iter_loop");
    a.fmul(10, 8, 8);        // f10 = zx^2
    a.fmul(11, 9, 9);        // f11 = zy^2
    a.fadd(12, 10, 11);      // f12 = zx^2 + zy^2
    a.fcmpu(0, 12, 4);       // > 4.0?
    a.bgt("iter_escaped");
    a.fmul(13, 8, 9);        // f13 = zx * zy
    a.fmadd(9, 13, 2, 25);   // f9  = zy = 2*zx*zy + c.y  (REAL PPC FMA!)
    a.fsub(8, 10, 11);       // f8  = zx^2 - zy^2
    a.fadd(8, 8, 24);        // f8  = zx = zx^2 - zy^2 + c.x
    a.addi(9, 9, 1);         // ++iter
    a.bdnz("iter_loop");

    // Inside Mandelbrot set -> color index 0 (velvet black)
    a.li(10, 0);
    a.b("store_px");

    a.label("iter_escaped");
    // Escaped at iter (0..63) -> smooth color index 1 + iter*4 (1..253)
    a.slwi(10, 9, 2);
    a.addi(10, 10, 1);

    a.label("store_px");
    a.stb(10, 0, 6);
    a.addi(6, 6, 1);
    a.fadd(6, 6, 14);    // cx += dx
    a.addi(7, 7, -1);
    a.cmpwi(7, 0);
    a.bne("col_loop");

    a.fadd(7, 7, 15);    // cy += dy
    a.addi(5, 5, -1);
    a.cmpwi(5, 0);
    a.bne("row_loop");

    // Measure elapsed microseconds -> dtMs (r29) & fps (r30)
    a.addi(3, 2, kT1Off); a.callTVector(impOff(38)); // Microseconds(&t1)
    a.lwz(3, static_cast<int16_t>(kT0Off + 4), 2);
    a.lwz(4, static_cast<int16_t>(kT1Off + 4), 2);
    a.subf(3, 3, 4);     // dtUs = t1.lo - t0.lo
    a.li(4, 1000);
    a.divw(29, 3, 4);    // r29 = dtMs
    a.cmpwi(29, 1); a.bge("ms_ok"); a.li(29, 1); a.label("ms_ok");
    a.li(3, 1000);
    a.divw(30, 3, 29);   // r30 = fps

    // =========================================================================
    // BLIT FRACTAL + DRAW HUD TOOLBAR (no fractal recompute needed on palette change!)
    // =========================================================================
    a.label("blit_and_hud");
    a.mr(3, 20); a.callTVector(impOff(13)); // SetPort(winPtr)

    // Install active palette CTabHandle into gwPixMap->pmTable (+42)
    a.slwi(3, 27, 2);
    a.addi(4, 2, kClutsOff);
    a.lwzx(5, 4, 3);     // r5 = clutHandles[palIdx]
    a.lwz(6, 0, 25);     // *gwPixMapH
    a.stw(5, 42, 6);     // pm->pmTable = clutHandles[palIdx]

    // Draw HUD Toolbar (0, 0, winW, kHudH)
    a.addi(3, 2, kDstRectOff); a.li(4, 0); a.li(5, 0); a.mr(6, 21); a.li(7, kHudH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kDstRectOff); a.callTVector(impOff(15)); // EraseRect

    a.li(3, 3); a.callTVector(impOff(19));  // TextFont(Geneva)
    a.li(3, 12); a.callTVector(impOff(20));
    auto drawBtn = [&](int16_t l, int16_t r, int16_t lbl) {
        a.addi(3, 2, kDstRectOff); a.li(4, l); a.li(5, 4); a.li(6, r); a.li(7, 22);
        a.callTVector(impOff(14));
        a.addi(3, 2, kDstRectOff); a.li(4, 6); a.li(5, 6); a.callTVector(impOff(16));
        a.li(3, static_cast<int16_t>(l + 6)); a.li(4, 16); a.callTVector(impOff(17));
        a.addi(3, 2, lbl); a.callTVector(impOff(21));
    };
    drawBtn(6,   82, sBPal);
    drawBtn(88, 154, sBReset);
    drawBtn(160, 242, sBOut);
    auto drawBtnReg = [&](int16_t l, int16_t r, uint32_t lblReg) {
        a.addi(3, 2, kDstRectOff); a.li(4, l); a.li(5, 4); a.li(6, r); a.li(7, 22);
        a.callTVector(impOff(14));
        a.addi(3, 2, kDstRectOff); a.li(4, 6); a.li(5, 6); a.callTVector(impOff(16));
        a.li(3, static_cast<int16_t>(l + 6)); a.li(4, 16); a.callTVector(impOff(17));
        a.mr(3, lblReg); a.callTVector(impOff(21));
    };
    a.lwz(3, kJuliaOff, 2);
    a.addi(31, 2, sBJuliaOff);
    a.cmpwi(3, 0); a.beq("lbl_j_off"); a.addi(31, 2, sBJuliaOn); a.label("lbl_j_off");
    drawBtnReg(248, 318, 31);
    a.lwz(3, kCycleOff, 2);
    a.addi(31, 2, sBCycOff);
    a.cmpwi(3, 0); a.beq("lbl_c_off"); a.addi(31, 2, sBCycOn); a.label("lbl_c_off");
    drawBtnReg(324, 396, 31);

    // Bottom status bar (0, winH - kStatusH, winW, winH): mode | palette | zoom | timing | center
    a.addi(3, 2, kDstRectOff); a.li(4, 0); a.addi(5, 22, static_cast<int16_t>(-kStatusH)); a.mr(6, 21); a.mr(7, 22);
    a.callTVector(impOff(14));
    a.addi(3, 2, kDstRectOff); a.callTVector(impOff(15)); // EraseRect
    a.li(3, 0); a.addi(4, 22, static_cast<int16_t>(-kStatusH)); a.callTVector(impOff(17));
    a.mr(3, 21); a.addi(4, 22, static_cast<int16_t>(-kStatusH)); a.callTVector(impOff(18));
    a.lwz(3, kJuliaOff, 2);
    a.addi(5, 2, cModeM);
    a.cmpwi(3, 0); a.beq("st_mode"); a.addi(5, 2, cModeJ); a.label("st_mode");
    a.addi(6, 2, cPal0);
    a.cmpwi(27, 1); a.bne("pn_not1"); a.addi(6, 2, cPal1); a.label("pn_not1");
    a.cmpwi(27, 2); a.bne("pn_not2"); a.addi(6, 2, cPal2); a.label("pn_not2");
    a.cmpwi(27, 3); a.bne("pn_not3"); a.addi(6, 2, cPal3); a.label("pn_not3");
    a.lwz(3, kCycleOff, 2);
    a.addi(7, 2, cEmpty);
    a.cmpwi(3, 0); a.beq("st_cyc"); a.addi(7, 2, cCycling); a.label("st_cyc");
    // sprintf(hudBuf+1, fmt, mode, pal, cyc, zoom, ms, fps, (double)cx, (double)cy)
    a.mr(8, 28);
    a.mr(9, 29);
    a.mr(10, 30);
    a.lfd(1, kCurCxOff, 2);
    a.lfd(2, kCurCyOff, 2);
    a.fsub(3, 2, 2); // f3 = +0.0
    a.fsub(2, 3, 2); // f2 = 0 - cy: display imaginary axis upward (screen y grows downward), never "-0.000000"
    a.addi(3, 2, static_cast<int16_t>(kHudBufOff + 1));
    a.addi(4, 2, cFmt);
    a.callTVector(impOff(39)); // sprintf
    a.addi(3, 2, static_cast<int16_t>(kHudBufOff + 1));
    a.callTVector(impOff(40)); // strlen
    a.cmpwi(3, 126); a.ble("st_len_ok"); a.li(3, 126); a.label("st_len_ok");
    a.stb(3, kHudBufOff, 2);
    a.li(3, 8); a.addi(4, 22, -6); a.callTVector(impOff(17));
    a.addi(3, 2, kHudBufOff); a.callTVector(impOff(21)); // DrawString

    // Divider line at y = kHudH - 1
    a.li(3, 0); a.li(4, static_cast<int16_t>(kHudH - 1)); a.callTVector(impOff(17));
    a.mr(3, 21); a.li(4, static_cast<int16_t>(kHudH - 1)); a.callTVector(impOff(18));

    // CopyBits(gw + 2, winPtr + 2, &srcRect(0,0,320,240), &dstRect(0,kHudH,winW,winH), srcCopy, 0)
    a.addi(3, 2, kSrcRectOff); a.li(4, 0); a.li(5, 0); a.li(6, kFracW); a.li(7, kFracH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kDstRectOff); a.li(4, 0); a.li(5, kHudH); a.mr(6, 21); a.addi(7, 22, static_cast<int16_t>(-kStatusH));
    a.callTVector(impOff(14));
    a.addi(3, 24, 2);
    a.addi(4, 20, 2);
    a.addi(5, 2, kSrcRectOff);
    a.addi(6, 2, kDstRectOff);
    a.li(7, 0); // srcCopy
    a.li(8, 0);
    a.callTVector(impOff(37)); // CopyBits!

    // =========================================================================
    // EVENT LOOP
    // =========================================================================
    a.label("ev_loop");
    a.li(3, -1); a.addi(4, 2, kEvtOff); a.li(5, 2); a.li(6, 0);
    a.callTVector(impOff(22)); // WaitNextEvent
    a.cmpwi(3, 0); a.beq("ev_idle");

    a.lhz(3, kEvtOff + 0, 2); // evt.what
    a.cmpwi(3, 1); a.beq("ev_mousedown");
    a.cmpwi(3, 3); a.beq("ev_keydown");
    a.cmpwi(3, 6); a.beq("ev_update");
    a.b("ev_loop");

    a.label("ev_update");
    a.mr(3, 20); a.callTVector(impOff(23)); // BeginUpdate
    a.mr(3, 20); a.callTVector(impOff(24)); // EndUpdate
    a.b("blit_and_hud");

    a.label("ev_keydown");
    a.lwz(3, kEvtOff + 2, 2);
    a.andi_(3, 3, 0x00FFu);
    a.lhz(4, kEvtOff + 14, 2);
    a.andi_(4, 4, 0x0100u);
    a.cmpwi(4, 0);
    a.beq("key_plain");
    a.callTVector(impOff(10)); // MenuKey
    a.cmpwi(3, 0);
    a.bne("dispatch_menu");
    a.b("ev_loop");

    a.label("key_plain");
    a.cmpwi(3, 'p'); a.beq("act_palette");
    a.cmpwi(3, 'P'); a.beq("act_palette");
    a.cmpwi(3, 'r'); a.beq("act_reset");
    a.cmpwi(3, 'R'); a.beq("act_reset");
    a.cmpwi(3, '-'); a.beq("act_zoomout");
    a.cmpwi(3, 'j'); a.beq("act_julia");
    a.cmpwi(3, 'J'); a.beq("act_julia");
    a.cmpwi(3, 'c'); a.beq("act_cycle");
    a.cmpwi(3, 'C'); a.beq("act_cycle");
    a.cmpwi(3, 'q'); a.beq("do_exit");
    a.cmpwi(3, 'Q'); a.beq("do_exit");
    a.cmpwi(3, 27);  a.beq("do_exit");
    a.b("ev_loop");

    a.label("ev_mousedown");
    a.lwz(3, kEvtOff + 10, 2);
    a.addi(4, 2, kHitWinOff);
    a.callTVector(impOff(25)); // FindWindow
    a.mr(5, 3);
    a.cmpwi(5, 1); a.beq("do_menu");
    a.cmpwi(5, 6); a.beq("do_goaway");
    a.cmpwi(5, 4); a.beq("do_drag");
    a.cmpwi(5, 7); a.beq("do_zoom");
    a.cmpwi(5, 8); a.beq("do_zoom");
    a.cmpwi(5, 3); a.bne("ev_loop");

    a.mr(3, 20); a.callTVector(impOff(13));
    a.lwz(3, kEvtOff + 10, 2); a.stw(3, kPtOff, 2);
    a.addi(3, 2, kPtOff); a.callTVector(impOff(26)); // GlobalToLocal
    a.lha(4, kPtOff + 0, 2); // localY
    a.lha(3, kPtOff + 2, 2); // localX

    // HUD Toolbar buttons (localY < kHudH)?
    a.cmpwi(4, kHudH); a.bge("click_fractal");
    a.cmpwi(3, 85);  a.blt("act_palette");
    a.cmpwi(3, 157); a.blt("act_reset");
    a.cmpwi(3, 245); a.blt("act_zoomout");
    a.cmpwi(3, 321); a.blt("act_julia");
    a.cmpwi(3, 399); a.blt("act_cycle");
    a.b("ev_loop");

    // Click inside fractal -> 2x zoom centered at clicked complex coordinate!
    // Uses classic Apple PPC IEEE-754 int->double bias conversion (0x43300000 ^ 0x80000000)
    a.label("click_fractal");
    // Ignore clicks on the bottom status bar
    a.addi(5, 22, static_cast<int16_t>(-kStatusH));
    a.cmpw(4, 5); a.bge("ev_loop");
    // localX in r3, fracY = localY - kHudH in r4, fracH = winH - kHudH - kStatusH in r5
    a.addi(4, 4, static_cast<int16_t>(-kHudH));
    a.addi(5, 22, static_cast<int16_t>(-(kHudH + kStatusH)));
    a.lfd(10, kIntBiasOff, 2);
    a.lis(6, 0x4330);
    a.stw(6, kIntTmpOff, 2);

    auto intRegToFpr = [&](uint32_t gprIn, uint32_t fprOut) {
        a.xoris(7, gprIn, 0x8000u);
        a.stw(7, static_cast<int16_t>(kIntTmpOff + 4), 2);
        a.lfd(fprOut, kIntTmpOff, 2);
        a.fsub(fprOut, fprOut, 10);
    };
    intRegToFpr(3,  1); // f1 = (double)localX
    intRegToFpr(21, 2); // f2 = (double)winW
    intRegToFpr(4,  3); // f3 = (double)fracY
    intRegToFpr(5,  4); // f4 = (double)fracH

    a.lfd(5, kCurCxOff,    2);
    a.lfd(6, kCurCyOff,    2);
    a.lfd(7, kCurScaleOff, 2);
    a.lfd(8, kHalfOff,     2);
    a.lfd(9, kAspectOff,   2);

    // newCx = curCx + (localX/winW - 0.5) * curScale
    a.fdiv(1, 1, 2); a.fsub(1, 1, 8); a.fmadd(5, 1, 7, 5);
    // newCy = curCy + (fracY/fracH - 0.5) * (curScale * 0.75)
    a.fdiv(3, 3, 4); a.fsub(3, 3, 8); a.fmul(11, 7, 9); a.fmadd(6, 3, 11, 6);
    // newScale = curScale * 0.5 (click) or * 2.0 (Shift+click zooms OUT around the clicked point)
    a.lhz(3, kEvtOff + 14, 2);
    a.andi_(3, 3, 0x0200u);
    a.cmpwi(3, 0);
    a.bne("click_zoom_out");
    a.fmul(7, 7, 8);
    a.stfd(5, kCurCxOff,    2);
    a.stfd(6, kCurCyOff,    2);
    a.stfd(7, kCurScaleOff, 2);
    a.add(28, 28, 28); // zoomFactor *= 2
    a.b("compute_fractal");
    a.label("click_zoom_out");
    a.lfd(12, kTwoOff, 2);
    a.fmul(7, 7, 12);
    a.stfd(5, kCurCxOff,    2);
    a.stfd(6, kCurCyOff,    2);
    a.stfd(7, kCurScaleOff, 2);
    a.cmpwi(28, 1); a.ble("compute_fractal");
    a.srwi(28, 28, 1);
    a.b("compute_fractal");

    // Palette color cycling: rotate CLUT entries 1..255 by one slot per idle tick (entry 0 = set interior)
    a.label("ev_idle");
    a.lwz(3, kCycleOff, 2);
    a.cmpwi(3, 0);
    a.beq("ev_loop");
    a.slwi(3, 27, 2);
    a.addi(4, 2, kClutsOff);
    a.lwzx(5, 4, 3);          // r5 = active CTabHandle
    a.lwz(31, 0, 5);          // r31 = *h (ColorTable)
    a.lwz(3, 16, 31); a.stw(3, kTmpEntryOff, 2);        // save entry 1 (8 bytes @ +16)
    a.lwz(3, 20, 31); a.stw(3, static_cast<int16_t>(kTmpEntryOff + 4), 2);
    a.addi(3, 31, 24);        // src = entry 2
    a.addi(4, 31, 16);        // dst = entry 1
    a.li(5, 254 * 8);
    a.callTVector(impOff(33)); // BlockMove (overlap-safe)
    a.lwz(3, kTmpEntryOff, 2); a.stw(3, static_cast<int16_t>(8 + 255 * 8), 31);
    a.lwz(3, static_cast<int16_t>(kTmpEntryOff + 4), 2); a.stw(3, static_cast<int16_t>(8 + 255 * 8 + 4), 31);
    a.lwz(3, 0, 31); a.addi(3, 3, 1); a.stw(3, 0, 31); // bump ctSeed -> invalidate color caches
    // Mark as a device table (ctFlags bit 15) so entries are positional, not keyed by their (rotated) value field
    a.lhz(3, 4, 31); a.ori(3, 3, 0x8000u); a.sth(3, 4, 31);
    a.b("blit_and_hud");

    a.label("act_julia");
    a.lwz(3, kJuliaOff, 2);
    a.li(4, 1);
    a.cmpwi(3, 0); a.beq("julia_set"); a.li(4, 0); a.label("julia_set");
    a.stw(4, kJuliaOff, 2);
    a.b("act_reset");

    a.label("act_cycle");
    a.lwz(3, kCycleOff, 2);
    a.li(4, 1);
    a.cmpwi(3, 0); a.beq("cycle_set"); a.li(4, 0); a.label("cycle_set");
    a.stw(4, kCycleOff, 2);
    a.b("blit_and_hud");

    a.label("act_palette");
    a.addi(27, 27, 1);
    a.andi_(27, 27, 3u);
    a.b("blit_and_hud"); // Instant 60 FPS palette switch!

    a.label("act_reset");
    a.lwz(3, kJuliaOff, 2);
    a.cmpwi(3, 0);
    a.bne("reset_julia");
    a.lfd(1, kInitCxOff, 2); a.stfd(1, kCurCxOff,    2);
    a.lfd(1, kInitCyOff, 2); a.stfd(1, kCurCyOff,    2);
    a.lfd(1, kInitScOff, 2); a.stfd(1, kCurScaleOff, 2);
    a.li(28, 1);
    a.b("compute_fractal");
    a.label("reset_julia");
    a.lfd(1, kJInitCxOff, 2); a.stfd(1, kCurCxOff,    2);
    a.lfd(1, kZeroOff,    2); a.stfd(1, kCurCyOff,    2);
    a.lfd(1, kJInitScOff, 2); a.stfd(1, kCurScaleOff, 2);
    a.li(28, 1);
    a.b("compute_fractal");

    a.label("act_zoomout");
    a.cmpwi(28, 1); a.ble("ev_loop");
    a.lfd(1, kCurScaleOff, 2); a.lfd(2, kTwoOff, 2);
    a.fmul(1, 1, 2); a.stfd(1, kCurScaleOff, 2);
    a.srwi(28, 28, 1);
    a.b("compute_fractal");

    a.label("do_menu");
    a.lwz(3, kEvtOff + 10, 2); a.callTVector(impOff(9));
    a.label("dispatch_menu");
    a.mr(31, 3);
    a.li(3, 0); a.callTVector(impOff(11)); // HiliteMenu(0)
    a.cmpwi(31, 0); a.beq("ev_loop");
    a.srwi16(6, 31); a.andi_(7, 31, 0xFFFFu);
    a.cmpwi(6, 129); a.beq("m_file");
    a.cmpwi(6, 130); a.beq("m_view");
    a.b("ev_loop");
    a.label("m_file");
    a.cmpwi(7, 1); a.beq("act_reset");
    a.cmpwi(7, 3); a.beq("do_exit");
    a.b("ev_loop");
    a.label("m_view");
    a.cmpwi(7, 1); a.beq("act_palette");
    a.cmpwi(7, 2); a.beq("act_zoomout");
    a.cmpwi(7, 3); a.beq("act_julia");
    a.cmpwi(7, 4); a.beq("act_cycle");
    a.b("ev_loop");

    a.label("do_goaway");
    a.lwz(3, kHitWinOff, 2); a.lwz(4, kEvtOff + 10, 2);
    a.callTVector(impOff(28));
    a.cmpwi(3, 0); a.bne("do_exit");
    a.b("ev_loop");

    a.label("do_drag");
    a.lwz(3, kHitWinOff, 2); a.lwz(4, kEvtOff + 10, 2); a.addi(5, 23, 86);
    a.callTVector(impOff(27));
    a.b("blit_and_hud");

    a.label("do_zoom");
    a.mr(31, 5);
    a.lwz(3, kHitWinOff, 2); a.lwz(4, kEvtOff + 10, 2); a.mr(5, 31);
    a.callTVector(impOff(29));
    a.cmpwi(3, 0); a.beq("ev_loop");
    a.lwz(3, kHitWinOff, 2); a.mr(4, 31); a.li(5, 1);
    a.callTVector(impOff(30));
    a.lha(3, 18, 20); a.lha(4, 22, 20); a.subf(21, 3, 4);
    a.lha(3, 16, 20); a.lha(4, 20, 20); a.subf(22, 3, 4);
    a.b("blit_and_hud");

    a.label("do_exit");
    a.callTVector(impOff(31)); // ExitToShell
    a.blr();

    if (!a.resolve()) return false;

    // Assemble genuine Apple PEF ('Joy!peff', 'pwpc') binary
    std::vector<uint8_t> codeRaw;
    codeRaw.reserve(a.code.size() * 4u);
    for (uint32_t w : a.code) pushPEFBE32(codeRaw, w);

    std::string strTbl;
    auto addLdrStr = [&](const std::string& s) -> uint32_t {
        uint32_t off = static_cast<uint32_t>(strTbl.size());
        strTbl.append(s);
        strTbl.push_back('\0');
        return off;
    };
    uint32_t libNameOff = addLdrStr("InterfaceLib");
    std::vector<uint32_t> symNameOffs;
    symNameOffs.reserve(imps.size());
    for (const auto& imp : imps) symNameOffs.push_back(addLdrStr(imp.name));

    std::vector<uint16_t> relocs = {
        0x4600u,
        static_cast<uint16_t>(0x4A00u | ((imps.size() - 1u) & 0x01FFu))
    };

    uint32_t relocInstrOff = 56u + 24u + static_cast<uint32_t>(imps.size()) * 4u + 12u;
    uint32_t loaderStrOff  = relocInstrOff + static_cast<uint32_t>(relocs.size()) * 2u;

    std::vector<uint8_t> ldr;
    pushPEFBE32(ldr, 1u); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, 0xFFFFFFFFu); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, 0xFFFFFFFFu); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, 1u);
    pushPEFBE32(ldr, static_cast<uint32_t>(imps.size()));
    pushPEFBE32(ldr, 1u);
    pushPEFBE32(ldr, relocInstrOff);
    pushPEFBE32(ldr, loaderStrOff);
    pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u);

    pushPEFBE32(ldr, libNameOff);
    pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, static_cast<uint32_t>(imps.size()));
    pushPEFBE32(ldr, 0u);
    ldr.push_back(0); ldr.push_back(0); pushPEFBE16(ldr, 0);

    for (size_t i = 0; i < imps.size(); ++i) {
        pushPEFBE32(ldr, (static_cast<uint32_t>(imps[i].cls) << 24) | (symNameOffs[i] & 0x00FFFFFFu));
    }
    pushPEFBE16(ldr, 1u); pushPEFBE16(ldr, 0u);
    pushPEFBE32(ldr, static_cast<uint32_t>(relocs.size()));
    pushPEFBE32(ldr, 0u);
    for (uint16_t r : relocs) pushPEFBE16(ldr, r);
    ldr.insert(ldr.end(), strTbl.begin(), strTbl.end());

    uint32_t codeOff = 128u;
    uint32_t dataOff = codeOff + ((static_cast<uint32_t>(codeRaw.size()) + 15u) & ~15u);
    uint32_t ldrOff  = dataOff + ((static_cast<uint32_t>(data.size()) + 15u) & ~15u);

    outDataFork.clear();
    pushPEFBE32(outDataFork, PEFLoader::PEF_TAG1);
    pushPEFBE32(outDataFork, PEFLoader::PEF_TAG2);
    pushPEFBE32(outDataFork, PEFLoader::ARCH_PWPC);
    pushPEFBE32(outDataFork, 1u);
    pushPEFBE32(outDataFork, 0u); pushPEFBE32(outDataFork, 0u);
    pushPEFBE32(outDataFork, 0u); pushPEFBE32(outDataFork, 0u);
    pushPEFBE16(outDataFork, 3u);
    pushPEFBE16(outDataFork, 2u);
    pushPEFBE32(outDataFork, 0u);

    auto pushSecHdr = [&](uint32_t sz, uint32_t off, uint8_t kind) {
        pushPEFBE32(outDataFork, 0xFFFFFFFFu);
        pushPEFBE32(outDataFork, 0u);
        pushPEFBE32(outDataFork, sz);
        pushPEFBE32(outDataFork, sz);
        pushPEFBE32(outDataFork, sz);
        pushPEFBE32(outDataFork, off);
        outDataFork.push_back(kind);
        outDataFork.push_back(1);
        outDataFork.push_back(4);
        outDataFork.push_back(0);
    };
    pushSecHdr(static_cast<uint32_t>(codeRaw.size()), codeOff, kPEFCodeSection);
    pushSecHdr(static_cast<uint32_t>(data.size()),    dataOff, kPEFUnpackedDataSection);
    pushSecHdr(static_cast<uint32_t>(ldr.size()),     ldrOff,  kPEFLoaderSection);

    outDataFork.resize(codeOff, 0);
    outDataFork.insert(outDataFork.end(), codeRaw.begin(), codeRaw.end());
    outDataFork.resize(dataOff, 0);
    outDataFork.insert(outDataFork.end(), data.begin(), data.end());
    outDataFork.resize(ldrOff, 0);
    outDataFork.insert(outDataFork.end(), ldr.begin(), ldr.end());

    outRsrc = ResourceFork{};
    std::vector<uint8_t> cfrg;
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 1);
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0);
    pushPEFBE32(cfrg, 1);
    const std::string fragName = "Mandelbrot (PPC)";
    uint16_t memberSize = static_cast<uint16_t>((43u + fragName.size() + 3u) & ~3u);
    pushPEFBE32(cfrg, PEFLoader::ARCH_PWPC);
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0);
    pushPEFBE32(cfrg, 65536u);
    pushPEFBE16(cfrg, 0);
    cfrg.push_back(1); cfrg.push_back(1);
    pushPEFBE32(cfrg, 0u);
    pushPEFBE32(cfrg, static_cast<uint32_t>(outDataFork.size()));
    pushPEFBE32(cfrg, 0u);
    pushPEFBE16(cfrg, 0u); pushPEFBE16(cfrg, 0u);
    pushPEFBE16(cfrg, memberSize);
    cfrg.push_back(static_cast<uint8_t>(fragName.size()));
    cfrg.insert(cfrg.end(), fragName.begin(), fragName.end());
    while (cfrg.size() < 32u + memberSize) cfrg.push_back(0);

    outRsrc.addResource(fourCC("cfrg"), 0, cfrg, "Mandelbrot (PPC)");
    outRsrc.addResource(fourCC("HRES"), 0, {0x00, 0x01}, "HiRes");
    std::vector<uint8_t> sizeRes;
    pushPEFBE16(sizeRes, 0x5880u);
    pushPEFBE32(sizeRes, 4u * 1024u * 1024u);
    pushPEFBE32(sizeRes, 2u * 1024u * 1024u);
    outRsrc.addResource(fourCC("SIZE"), -1, sizeRes, "SIZE");

    return true;
}

// Shared compact PEF + 'cfrg'/'HRES'/'SIZE' packager for built-in PPC demos
namespace {
bool packageSimplePPCApp(const std::string& fragName,
                         const std::vector<uint32_t>& codeInsns,
                         const std::vector<uint8_t>& dataBytes,
                         const std::vector<std::pair<const char*, uint8_t>>& imps,
                         std::vector<uint8_t>& outDataFork,
                         ResourceFork& outRsrc) {
    std::vector<uint8_t> codeRaw;
    codeRaw.reserve(codeInsns.size() * 4u);
    for (uint32_t w : codeInsns) pushPEFBE32(codeRaw, w);

    std::string strTbl;
    auto addStr = [&](const std::string& s) -> uint32_t {
        uint32_t off = static_cast<uint32_t>(strTbl.size());
        strTbl.append(s); strTbl.push_back('\0');
        return off;
    };
    uint32_t libNameOff = addStr("InterfaceLib");
    std::vector<uint32_t> symOffs;
    for (const auto& imp : imps) symOffs.push_back(addStr(imp.first));

    std::vector<uint16_t> relocs = {0x4600u, static_cast<uint16_t>(0x4A00u | ((imps.size() - 1u) & 0x01FFu))};
    uint32_t relocInstrOff = 56u + 24u + static_cast<uint32_t>(imps.size()) * 4u + 12u;
    uint32_t loaderStrOff  = relocInstrOff + static_cast<uint32_t>(relocs.size()) * 2u;

    std::vector<uint8_t> ldr;
    pushPEFBE32(ldr, 1u); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, 0xFFFFFFFFu); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, 0xFFFFFFFFu); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, 1u); pushPEFBE32(ldr, static_cast<uint32_t>(imps.size()));
    pushPEFBE32(ldr, 1u); pushPEFBE32(ldr, relocInstrOff); pushPEFBE32(ldr, loaderStrOff);
    pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, libNameOff); pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, static_cast<uint32_t>(imps.size())); pushPEFBE32(ldr, 0u);
    ldr.push_back(0); ldr.push_back(0); pushPEFBE16(ldr, 0);
    for (size_t i = 0; i < imps.size(); ++i) {
        pushPEFBE32(ldr, (static_cast<uint32_t>(imps[i].second) << 24) | (symOffs[i] & 0x00FFFFFFu));
    }
    pushPEFBE16(ldr, 1u); pushPEFBE16(ldr, 0u);
    pushPEFBE32(ldr, static_cast<uint32_t>(relocs.size())); pushPEFBE32(ldr, 0u);
    for (uint16_t r : relocs) pushPEFBE16(ldr, r);
    ldr.insert(ldr.end(), strTbl.begin(), strTbl.end());

    uint32_t codeOff = 128u;
    uint32_t dataOff = codeOff + ((static_cast<uint32_t>(codeRaw.size()) + 15u) & ~15u);
    uint32_t ldrOff  = dataOff + ((static_cast<uint32_t>(dataBytes.size()) + 15u) & ~15u);

    outDataFork.clear();
    pushPEFBE32(outDataFork, PEFLoader::PEF_TAG1);
    pushPEFBE32(outDataFork, PEFLoader::PEF_TAG2);
    pushPEFBE32(outDataFork, PEFLoader::ARCH_PWPC);
    pushPEFBE32(outDataFork, 1u);
    pushPEFBE32(outDataFork, 0u); pushPEFBE32(outDataFork, 0u);
    pushPEFBE32(outDataFork, 0u); pushPEFBE32(outDataFork, 0u);
    pushPEFBE16(outDataFork, 3u); pushPEFBE16(outDataFork, 2u); pushPEFBE32(outDataFork, 0u);
    auto pushSec = [&](uint32_t sz, uint32_t off, uint8_t kind) {
        pushPEFBE32(outDataFork, 0xFFFFFFFFu); pushPEFBE32(outDataFork, 0u);
        pushPEFBE32(outDataFork, sz); pushPEFBE32(outDataFork, sz); pushPEFBE32(outDataFork, sz);
        pushPEFBE32(outDataFork, off);
        outDataFork.push_back(kind); outDataFork.push_back(1); outDataFork.push_back(4); outDataFork.push_back(0);
    };
    pushSec(static_cast<uint32_t>(codeRaw.size()),   codeOff, kPEFCodeSection);
    pushSec(static_cast<uint32_t>(dataBytes.size()), dataOff, kPEFUnpackedDataSection);
    pushSec(static_cast<uint32_t>(ldr.size()),       ldrOff,  kPEFLoaderSection);
    outDataFork.resize(codeOff, 0); outDataFork.insert(outDataFork.end(), codeRaw.begin(), codeRaw.end());
    outDataFork.resize(dataOff, 0); outDataFork.insert(outDataFork.end(), dataBytes.begin(), dataBytes.end());
    outDataFork.resize(ldrOff,  0); outDataFork.insert(outDataFork.end(), ldr.begin(), ldr.end());

    outRsrc = ResourceFork{};
    std::vector<uint8_t> cfrg;
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 1);
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0);
    pushPEFBE32(cfrg, 1);
    uint16_t mSz = static_cast<uint16_t>((43u + fragName.size() + 3u) & ~3u);
    pushPEFBE32(cfrg, PEFLoader::ARCH_PWPC);
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0);
    pushPEFBE32(cfrg, 65536u); pushPEFBE16(cfrg, 0);
    cfrg.push_back(1); cfrg.push_back(1);
    pushPEFBE32(cfrg, 0u); pushPEFBE32(cfrg, static_cast<uint32_t>(outDataFork.size()));
    pushPEFBE32(cfrg, 0u); pushPEFBE16(cfrg, 0u); pushPEFBE16(cfrg, 0u);
    pushPEFBE16(cfrg, mSz);
    cfrg.push_back(static_cast<uint8_t>(fragName.size()));
    cfrg.insert(cfrg.end(), fragName.begin(), fragName.end());
    while (cfrg.size() < 32u + mSz) cfrg.push_back(0);
    outRsrc.addResource(fourCC("cfrg"), 0, cfrg, fragName);
    outRsrc.addResource(fourCC("HRES"), 0, {0x00, 0x01}, "HiRes");
    std::vector<uint8_t> sizeRes;
    pushPEFBE16(sizeRes, 0x5880u); pushPEFBE32(sizeRes, 4u * 1024u * 1024u); pushPEFBE32(sizeRes, 2u * 1024u * 1024u);
    outRsrc.addResource(fourCC("SIZE"), -1, sizeRes, "SIZE");
    return true;
}
} // namespace

// Built-in PowerPC QuickDraw Styled Text & Color Shapes Showcase
bool buildQuickDrawPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    const std::vector<std::pair<const char*, uint8_t>> imps = {
        {"InitGraf",         kPEFTVectorSymbol}, // 0
        {"InitFonts",        kPEFTVectorSymbol}, // 1
        {"InitWindows",      kPEFTVectorSymbol}, // 2
        {"InitMenus",        kPEFTVectorSymbol}, // 3
        {"InitCursor",       kPEFTVectorSymbol}, // 4
        {"NewCWindow",       kPEFTVectorSymbol}, // 5
        {"SetPort",          kPEFTVectorSymbol}, // 6
        {"SetRect",          kPEFTVectorSymbol}, // 7
        {"EraseRect",        kPEFTVectorSymbol}, // 8
        {"PaintRect",        kPEFTVectorSymbol}, // 9
        {"FrameRect",        kPEFTVectorSymbol}, // 10
        {"FrameRoundRect",   kPEFTVectorSymbol}, // 11
        {"PaintOval",        kPEFTVectorSymbol}, // 12
        {"RGBForeColor",     kPEFTVectorSymbol}, // 13
        {"TextFont",         kPEFTVectorSymbol}, // 14
        {"TextFace",         kPEFTVectorSymbol}, // 15
        {"TextSize",         kPEFTVectorSymbol}, // 16
        {"MoveTo",           kPEFTVectorSymbol}, // 17
        {"LineTo",           kPEFTVectorSymbol}, // 18
        {"DrawString",       kPEFTVectorSymbol}, // 19
        {"PenSize",          kPEFTVectorSymbol}, // 20
        {"OpenPoly",         kPEFTVectorSymbol}, // 21
        {"ClosePoly",        kPEFTVectorSymbol}, // 22
        {"PaintPoly",        kPEFTVectorSymbol}, // 23
        {"FramePoly",        kPEFTVectorSymbol}, // 24
        {"KillPoly",         kPEFTVectorSymbol}, // 25
        {"NewGWorld",        kPEFTVectorSymbol}, // 26
        {"GetGWorldPixMap",  kPEFTVectorSymbol}, // 27
        {"LockPixels",       kPEFTVectorSymbol}, // 28
        {"GetPixBaseAddr",   kPEFTVectorSymbol}, // 29
        {"GetPixRowBytes",   kPEFTVectorSymbol}, // 30
        {"CopyBits",         kPEFTVectorSymbol}, // 31
        {"NewPixPat",        kPEFTVectorSymbol}, // 32
        {"NewPixMap",        kPEFTVectorSymbol}, // 33
        {"NewHandle",        kPEFTVectorSymbol}, // 34
        {"FillCRect",        kPEFTVectorSymbol}, // 35
        {"FillCOval",        kPEFTVectorSymbol}, // 36
        {"NewPalette",       kPEFTVectorSymbol}, // 37
        {"SetPalette",       kPEFTVectorSymbol}, // 38
        {"ActivatePalette",  kPEFTVectorSymbol}, // 39
        {"AnimatePalette",   kPEFTVectorSymbol}, // 40
        {"BlockMove",        kPEFTVectorSymbol}, // 41
        {"WaitNextEvent",    kPEFTVectorSymbol}, // 42
        {"FindWindow",       kPEFTVectorSymbol}, // 43
        {"DragWindow",       kPEFTVectorSymbol}, // 44
        {"TrackGoAway",      kPEFTVectorSymbol}, // 45
        {"ExitToShell",      kPEFTVectorSymbol}, // 46
        {"qd",               kPEFDataSymbol},    // 47
    };
    auto impOff = [](int i) -> int16_t { return static_cast<int16_t>(8 + i * 4); };

    // Data section layout (RTOC + off):
    //   [8..199]:   48 import slots
    //   [208..223]: EventRecord
    //   [224..231]: scratch Rect
    //   [232..239]: srcRect
    //   [240..247]: dstRect
    //   [248..251]: hitWin
    //   [252..255]: gw32 ptr
    //   [256..259]: gw8 ptr
    //   [260..263]: gw8 pmH
    //   [264..267]: pixPatH
    //   [268..271]: starPolyH
    //   [272..275]: palH
    //   [276..279]: ctStripH (64-entry doubled rainbow CTabHandle for AnimatePalette)
    //   [280..283]: ctLiveH (32-entry rotating CTabHandle for 8-bit palette strip GWorld)
    //   [284..287]: cycleOn (1 = cycling active)
    //   [288..295]: tmpEntry (8 B)
    //   [296..343]: 6 RGBColor slots (8 B stride)
    //   [344..399]: 8x8 32-bit PixPat tile? Placed dynamically after strings (256 B)
    constexpr int16_t kEvtOff     = 208;
    constexpr int16_t kRectOff    = 224;
    constexpr int16_t kSrcRectOff = 232;
    constexpr int16_t kDstRectOff = 240;
    constexpr int16_t kHitOff     = 248;
    constexpr int16_t kGw32Off    = 252;
    constexpr int16_t kGw8Off     = 256;
    constexpr int16_t kGw8PmOff   = 260;
    constexpr int16_t kPixPatOff  = 264;
    constexpr int16_t kStarOff    = 268;
    constexpr int16_t kPalOff     = 272;
    constexpr int16_t kCtDblOff   = 276;
    constexpr int16_t kCtLiveOff  = 280;
    constexpr int16_t kCycleOff   = 284;
    constexpr int16_t kTmpEntOff  = 288;
    constexpr int16_t kRgbOff     = 296;
    static_assert(8 + 48 * 4 <= kEvtOff, "import slots overlap EventRecord");

    std::vector<uint8_t> data(352, 0);
    auto putRgb = [&](int16_t off, uint16_t r, uint16_t g, uint16_t b) {
        data[off] = static_cast<uint8_t>(r >> 8); data[off + 1] = static_cast<uint8_t>(r & 0xFF);
        data[off + 2] = static_cast<uint8_t>(g >> 8); data[off + 3] = static_cast<uint8_t>(g & 0xFF);
        data[off + 4] = static_cast<uint8_t>(b >> 8); data[off + 5] = static_cast<uint8_t>(b & 0xFF);
    };
    putRgb(kRgbOff +  0, 0x0000, 0x0000, 0x0000); // Black
    putRgb(kRgbOff +  8, 0x1A1A, 0x4C4C, 0xB8B8); // Classic Mac Blue
    putRgb(kRgbOff + 16, 0xCCCC, 0x2222, 0x3333); // Crimson
    putRgb(kRgbOff + 24, 0x1E1E, 0x8888, 0x3E3E); // Emerald
    putRgb(kRgbOff + 32, 0x6666, 0x3333, 0x9999); // Royal Purple
    putRgb(kRgbOff + 40, 0xEEEE, 0x9999, 0x1111); // Amber Gold

    auto addPStr = [&](const std::string& s) -> int16_t {
        int16_t off = static_cast<int16_t>(data.size());
        data.push_back(static_cast<uint8_t>(s.size()));
        data.insert(data.end(), s.begin(), s.end());
        data.push_back(0);
        while (data.size() & 3u) data.push_back(0);
        return off;
    };
    int16_t sTitle   = addPStr("QuickDraw Direct-Color & Polygons Showcase (PPC)");
    int16_t sLblGW   = addPStr("32-bit GWorld (ditherCopy)");
    int16_t sLblStar = addPStr("Even-Odd Star Poly");
    int16_t sLblPat  = addPStr("32-bit PixPat Fill");
    int16_t sLblPal  = addPStr("AnimatePalette Live Color-Cycling (C: Pause/Play, P: Step, Q: Quit)");

    struct Sample { int16_t font; uint8_t face; int16_t rgbOff; int16_t y; int16_t strOff; };
    const Sample samples[] = {
        {FONT_CHICAGO, STYLE_PLAIN,                               0,  26, addPStr("Chicago 12 - Plain System Font")},
        {FONT_CHICAGO, STYLE_BOLD,                                8,  48, addPStr("Chicago 12 - Bold Face (0x01)")},
        {FONT_CHICAGO, STYLE_ITALIC,                             16,  70, addPStr("Chicago 12 - Slanted Italic (0x02)")},
        {FONT_CHICAGO, STYLE_UNDERLINE,                          24,  92, addPStr("Chicago 12 - Underlined (0x04)")},
        {FONT_CHICAGO, STYLE_OUTLINE,                             8, 116, addPStr("Chicago 12 - Hollow Outline (0x08)")},
        {FONT_CHICAGO, STYLE_SHADOW,                             32, 142, addPStr("Chicago 12 - Drop Shadow (0x10)")},
        {FONT_CHICAGO, STYLE_CONDENSE,                            0, 166, addPStr("Chicago 12 - Condensed (0x20)")},
        {FONT_CHICAGO, STYLE_EXTEND,                             16, 188, addPStr("Chicago 12 - Extended (0x40)")},
        {FONT_CHICAGO, STYLE_BOLD | STYLE_ITALIC | STYLE_UNDERLINE, 24, 212, addPStr("Bold + Italic + Underline")},
        {FONT_CHICAGO, STYLE_ITALIC | STYLE_SHADOW,              32, 238, addPStr("Italic + Drop Shadow")},
        {FONT_GENEVA,  STYLE_OUTLINE,                             8, 264, addPStr("Geneva 9 - Outline Specimen")},
        {FONT_MONACO,  STYLE_SHADOW | STYLE_UNDERLINE,            0, 286, addPStr("Monaco 9 - Shadow + Underline")},
    };

    // Embed 32-entry rainbow ColorTable entries (256 B) for initializing ctLiveH and ctDblH
    auto putBe16 = [&](uint16_t v) {
        data.push_back(static_cast<uint8_t>(v >> 8));
        data.push_back(static_cast<uint8_t>(v & 0xFF));
    };
    auto putBe32 = [&](uint32_t v) {
        putBe16(static_cast<uint16_t>(v >> 16));
        putBe16(static_cast<uint16_t>(v & 0xFFFF));
    };
    auto hsvToMac16 = [](double h, double s, double v, uint16_t& outR, uint16_t& outG, uint16_t& outB) {
        double c = v * s;
        double x = c * (1.0 - std::fabs(std::fmod(h / 60.0, 2.0) - 1.0));
        double m = v - c;
        double r = 0, g = 0, b = 0;
        if (h < 60) { r = c; g = x; }
        else if (h < 120) { r = x; g = c; }
        else if (h < 180) { g = c; b = x; }
        else if (h < 240) { g = x; b = c; }
        else if (h < 300) { r = x; b = c; }
        else { r = c; b = x; }
        auto q = [](double d) { return static_cast<uint16_t>(std::clamp(d * 65535.0, 0.0, 65535.0)); };
        outR = q(r + m); outG = q(g + m); outB = q(b + m);
    };
    constexpr int kPalN = 32;
    int16_t kCtLiveDataOff = static_cast<int16_t>(data.size());
    putBe32(0x0000A700u); putBe16(0x8000u); putBe16(static_cast<uint16_t>(kPalN - 1));
    for (int i = 0; i < kPalN; ++i) {
        uint16_t rr = 0, gg = 0, bb = 0;
        hsvToMac16((360.0 * i) / kPalN, 0.92, 0.98, rr, gg, bb);
        putBe16(static_cast<uint16_t>(i)); putBe16(rr); putBe16(gg); putBe16(bb);
    }
    int16_t kCtDblDataOff = static_cast<int16_t>(data.size());
    putBe32(0x0000A701u); putBe16(0x8000u); putBe16(static_cast<uint16_t>(kPalN * 2 - 1));
    for (int i = 0; i < kPalN * 2; ++i) {
        uint16_t rr = 0, gg = 0, bb = 0;
        hsvToMac16((360.0 * (i % kPalN)) / kPalN, 0.92, 0.98, rr, gg, bb);
        putBe16(static_cast<uint16_t>(i)); putBe16(rr); putBe16(gg); putBe16(bb);
    }
    // Embed 8x8 32-bit colorful PixPat tile (256 B: diagonal blue/gold/crimson/white weave)
    int16_t kTileOff = static_cast<int16_t>(data.size());
    const uint32_t tileCols[4] = {0x001A4CB8u, 0x00EE9911u, 0x00CC2233u, 0x00F4F6FAu};
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            putBe32(tileCols[((x / 2) + (y / 2)) & 3]);
        }
    }

    constexpr int16_t kWinW = 600, kWinH = 408;
    constexpr int16_t kGwW = 160, kGwH = 100;
    constexpr int16_t kStripW = 256, kStripH = 48;

    PPCAsm a;
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -128, 1);
    a.lwz(23, impOff(47), 2); // &qd
    a.addi(3, 23, 202); a.callTVector(impOff(0));
    a.callTVector(impOff(1)); a.callTVector(impOff(2));
    a.callTVector(impOff(3)); a.callTVector(impOff(4));

    // Create main color window {44, 20, 452, 620} (600x408)
    a.addi(3, 2, kRectOff); a.li(4, 20); a.li(5, 44); a.li(6, 620); a.li(7, 452);
    a.callTVector(impOff(7));
    a.li(3, 0); a.addi(4, 2, kRectOff); a.addi(5, 2, sTitle);
    a.li(6, 1); a.li(7, 0); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(5)); a.mr(20, 3);
    a.callTVector(impOff(6));

    // 1. Allocate 32-bit direct-color offscreen GWorld (160x100) and fill gradient in pure PPC asm
    a.addi(3, 2, kSrcRectOff); a.li(4, 0); a.li(5, 0); a.li(6, kGwW); a.li(7, kGwH);
    a.callTVector(impOff(7));
    a.addi(3, 2, kGw32Off); a.li(4, 32); a.addi(5, 2, kSrcRectOff); a.li(6, 0); a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(26));
    a.lwz(3, kGw32Off, 2); a.callTVector(impOff(27)); a.mr(24, 3); // pmH
    a.mr(3, 24); a.callTVector(impOff(28));
    a.mr(3, 24); a.callTVector(impOff(29)); a.mr(25, 3); // basePtr
    a.mr(3, 24); a.callTVector(impOff(30)); a.mr(26, 3); // rowBytes

    // Fill 32-bit RGB gradient: R = x * 255 / 159, G = y * 255 / 99, B = ((x ^ y) * 3) & 255
    // Keep current row base in r27, pixel cursor in r28
    a.mr(27, 25);
    a.li(21, 0); // y
    a.label("gw32_y");
    a.mr(28, 27);
    a.li(22, 0); // x
    a.label("gw32_x");
    a.mulli(3, 22, 255); a.li(4, kGwW - 1); a.divw(3, 3, 4); // R
    a.mulli(5, 21, 255); a.li(4, kGwH - 1); a.divw(5, 5, 4); // G
    a.subf(6, 22, 21); a.cmpwi(6, 0); a.bge("gw32_bpos"); a.neg(6, 6); a.label("gw32_bpos");
    a.mulli(6, 6, 3); a.andi_(6, 6, 0xFFu); // B = abs(y - x) * 3 & 0xFF
    a.slwi(3, 3, 16); a.slwi(5, 5, 8); a.add(3, 3, 5); a.add(3, 3, 6);
    a.stw(3, 0, 28);
    a.addi(28, 28, 4);
    a.addi(22, 22, 1);
    a.cmpwi(22, kGwW); a.blt("gw32_x");
    a.add(27, 27, 26);
    a.addi(21, 21, 1);
    a.cmpwi(21, kGwH); a.blt("gw32_y");

    // 2. Build 32-entry live CTabHandle + 64-entry doubled CTabHandle & attach Palette
    a.li(3, 8 + kPalN * 8); a.callTVector(impOff(34)); a.stw(3, kCtLiveOff, 2);
    a.lwz(4, 0, 3); a.addi(3, 2, kCtLiveDataOff); a.li(5, 8 + kPalN * 8); a.callTVector(impOff(41));
    a.li(3, 8 + kPalN * 2 * 8); a.callTVector(impOff(34)); a.stw(3, kCtDblOff, 2);
    a.lwz(4, 0, 3); a.addi(3, 2, kCtDblDataOff); a.li(5, 8 + kPalN * 2 * 8); a.callTVector(impOff(41));
    a.li(3, kPalN); a.lwz(4, kCtLiveOff, 2); a.li(5, 4); a.li(6, 0);
    a.callTVector(impOff(37)); a.stw(3, kPalOff, 2); // NewPalette(32, ctLiveH, pmAnimated, 0)
    a.mr(4, 3); a.mr(3, 20); a.li(5, 1);
    a.callTVector(impOff(38)); // SetPalette(win, palH, true)

    // 3. Allocate 8-bit offscreen GWorld (256x48) filled with 32 stripes (indices 0..31)
    a.addi(3, 2, kSrcRectOff); a.li(4, 0); a.li(5, 0); a.li(6, kStripW); a.li(7, kStripH);
    a.callTVector(impOff(7));
    a.addi(3, 2, kGw8Off); a.li(4, 8); a.addi(5, 2, kSrcRectOff); a.lwz(6, kCtLiveOff, 2); a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(26));
    a.lwz(3, kGw8Off, 2); a.callTVector(impOff(27)); a.stw(3, kGw8PmOff, 2); a.mr(24, 3);
    a.mr(3, 24); a.callTVector(impOff(28));
    a.mr(3, 24); a.callTVector(impOff(29)); a.mr(25, 3);
    a.mr(3, 24); a.callTVector(impOff(30)); a.mr(26, 3);
    a.mr(27, 25); a.li(21, 0);
    a.label("gw8_y");
    a.li(22, 0);
    a.label("gw8_x");
    a.srwi(3, 22, 3); // stripe = x / 8 in 0..31
    a.stbx(3, 27, 22);
    a.addi(22, 22, 1);
    a.cmpwi(22, kStripW); a.blt("gw8_x");
    a.add(27, 27, 26); a.addi(21, 21, 1);
    a.cmpwi(21, kStripH); a.blt("gw8_y");

    // 4. Build 32-bit patType=1 8x8 PixPatHandle
    a.callTVector(impOff(32)); a.stw(3, kPixPatOff, 2); // ppH
    a.callTVector(impOff(33)); a.mr(24, 3);             // pmH
    a.li(3, 256); a.callTVector(impOff(34)); a.mr(25, 3); // dataH
    a.lwz(4, 0, 25); a.addi(3, 2, kTileOff); a.li(5, 256); a.callTVector(impOff(41));
    a.lwz(6, 0, 24); // *pmH
    a.lis(3, static_cast<int16_t>(0x8000u)); a.ori(3, 3, 32u); a.sth(3, 4, 6); // rowBytes = 0x8020
    a.li(3, 0); a.sth(3, 6, 6); a.sth(3, 8, 6); a.li(3, 8); a.sth(3, 10, 6); a.sth(3, 12, 6); // bounds {0,0,8,8}
    a.li(3, 16); a.sth(3, 30, 6); // pixelType = RGBDirect
    a.li(3, 32); a.sth(3, 32, 6); // pixelSize = 32
    a.li(3, 3);  a.sth(3, 34, 6); // cmpCount = 3
    a.li(3, 8);  a.sth(3, 36, 6); // cmpSize = 8
    a.lwz(7, kPixPatOff, 2); a.lwz(7, 0, 7); // *ppH
    a.li(3, 1); a.sth(3, 0, 7);   // patType = 1
    a.stw(24, 2, 7);              // patMap = pmH
    a.stw(25, 6, 7);              // patData = dataH

    // 5. Record self-intersecting 5-point even-odd star polygon (centered in right-middle left box)
    a.callTVector(impOff(21)); a.stw(3, kStarOff, 2); // OpenPoly
    const int16_t starPts[6][2] = {
        {398, 168}, {429, 256}, {350, 200}, {446, 200}, {367, 256}, {398, 168}
    };
    a.li(3, starPts[0][0]); a.li(4, starPts[0][1]); a.callTVector(impOff(17));
    for (int i = 1; i < 6; ++i) {
        a.li(3, starPts[i][0]); a.li(4, starPts[i][1]); a.callTVector(impOff(18));
    }
    a.callTVector(impOff(22)); // ClosePoly

    // Initialize cycling state: cycleOn = 1, r28 = shift = 0
    a.li(3, 1); a.stw(3, kCycleOff, 2);
    a.li(29, 0); // palette shift counter (preserved across event loop)

    // =========================================================================
    // FULL REDRAW
    // =========================================================================
    a.label("redraw");
    a.mr(3, 20); a.callTVector(impOff(6));
    a.addi(3, 2, kRectOff); a.li(4, 0); a.li(5, 0); a.li(6, kWinW); a.li(7, kWinH);
    a.callTVector(impOff(7)); a.addi(3, 2, kRectOff); a.callTVector(impOff(8));

    // Left panel: styled QuickDraw text specimens
    for (const auto& sp : samples) {
        a.addi(3, 2, static_cast<int16_t>(kRgbOff + sp.rgbOff)); a.callTVector(impOff(13));
        a.li(3, sp.font); a.callTVector(impOff(14));
        a.li(3, sp.face); a.callTVector(impOff(15));
        a.li(3, 16); a.li(4, sp.y); a.callTVector(impOff(17));
        a.addi(3, 2, sp.strOff); a.callTVector(impOff(19));
    }
    a.addi(3, 2, kRgbOff); a.callTVector(impOff(13));
    a.li(3, FONT_CHICAGO); a.callTVector(impOff(14));
    a.li(3, STYLE_PLAIN); a.callTVector(impOff(15));

    // Subtle divider between left text column and right graphics panels
    a.li(3, 330); a.li(4, 10); a.callTVector(impOff(17));
    a.li(3, 330); a.li(4, 294); a.callTVector(impOff(18));

    // Right-top: 32-bit GWorld blitted via Bayer ditherCopy (mode 64)
    a.li(3, 344); a.li(4, 22); a.callTVector(impOff(17));
    a.addi(3, 2, sLblGW); a.callTVector(impOff(19));
    a.addi(3, 2, kSrcRectOff); a.li(4, 0); a.li(5, 0); a.li(6, kGwW); a.li(7, kGwH); a.callTVector(impOff(7));
    a.addi(3, 2, kDstRectOff); a.li(4, 344); a.li(5, 30); a.li(6, 584); a.li(7, 134); a.callTVector(impOff(7));
    a.lwz(3, kGw32Off, 2); a.addi(3, 3, 2);
    a.addi(4, 20, 2);
    a.addi(5, 2, kSrcRectOff); a.addi(6, 2, kDstRectOff);
    a.li(7, 64); // ditherCopy!
    a.li(8, 0);
    a.callTVector(impOff(31));
    a.addi(3, 2, kDstRectOff); a.callTVector(impOff(10));

    // Right-middle left: even-odd 5-point star polygon (crimson fill + black 2px frame)
    a.li(3, 344); a.li(4, 158); a.callTVector(impOff(17));
    a.addi(3, 2, sLblStar); a.callTVector(impOff(19));
    a.addi(3, 2, static_cast<int16_t>(kRgbOff + 16)); a.callTVector(impOff(13));
    a.lwz(3, kStarOff, 2); a.callTVector(impOff(23)); // PaintPoly
    a.addi(3, 2, kRgbOff); a.callTVector(impOff(13));
    a.li(3, 2); a.li(4, 2); a.callTVector(impOff(20));
    a.lwz(3, kStarOff, 2); a.callTVector(impOff(24)); // FramePoly
    a.li(3, 1); a.li(4, 1); a.callTVector(impOff(20));

    // Right-middle right: 32-bit multi-color PixPat fill (FillCRect + FillCOval)
    a.li(3, 472); a.li(4, 158); a.callTVector(impOff(17));
    a.addi(3, 2, sLblPat); a.callTVector(impOff(19));
    a.addi(3, 2, kRectOff); a.li(4, 472); a.li(5, 168); a.li(6, 584); a.li(7, 212); a.callTVector(impOff(7));
    a.addi(3, 2, kRectOff); a.lwz(4, kPixPatOff, 2); a.callTVector(impOff(35)); // FillCRect
    a.addi(3, 2, kRectOff); a.callTVector(impOff(10));
    a.addi(3, 2, kRectOff); a.li(4, 472); a.li(5, 220); a.li(6, 584); a.li(7, 266); a.callTVector(impOff(7));
    a.addi(3, 2, kRectOff); a.lwz(4, kPixPatOff, 2); a.callTVector(impOff(36)); // FillCOval

    // Bottom panel caption
    a.li(3, 16); a.li(4, 314); a.callTVector(impOff(17));
    a.addi(3, 2, sLblPal); a.callTVector(impOff(19));

    // Blit palette strip (and re-run on every color-cycle tick!)
    a.label("blit_strip");
    a.mr(3, 20); a.callTVector(impOff(6));
    a.addi(3, 2, kSrcRectOff); a.li(4, 0); a.li(5, 0); a.li(6, kStripW); a.li(7, kStripH); a.callTVector(impOff(7));
    a.addi(3, 2, kDstRectOff); a.li(4, 16); a.li(5, 324); a.li(6, 584); a.li(7, 376); a.callTVector(impOff(7));
    a.lwz(3, kGw8Off, 2); a.addi(3, 3, 2);
    a.addi(4, 20, 2);
    a.addi(5, 2, kSrcRectOff); a.addi(6, 2, kDstRectOff);
    a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(31));
    a.addi(3, 2, kDstRectOff); a.callTVector(impOff(10));

    // =========================================================================
    // EVENT LOOP
    // =========================================================================
    a.label("ev_loop");
    a.li(3, -1); a.addi(4, 2, kEvtOff); a.li(5, 2); a.li(6, 0);
    a.callTVector(impOff(42));
    a.cmpwi(3, 0); a.beq("ev_idle");
    a.lhz(3, kEvtOff, 2);
    a.cmpwi(3, 6); a.beq("redraw");
    a.cmpwi(3, 3); a.beq("do_key");
    a.cmpwi(3, 1); a.bne("ev_loop");
    a.lwz(3, kEvtOff + 10, 2); a.addi(4, 2, kHitOff); a.callTVector(impOff(43));
    a.cmpwi(3, 6); a.beq("do_goaway");
    a.cmpwi(3, 4); a.bne("ev_loop");
    a.lwz(3, kHitOff, 2); a.lwz(4, kEvtOff + 10, 2); a.addi(5, 23, 86);
    a.callTVector(impOff(44)); a.b("redraw");

    a.label("ev_idle");
    a.lwz(3, kCycleOff, 2);
    a.cmpwi(3, 0); a.beq("ev_loop");
    a.label("step_cycle");
    // Rotate live CTabHandle entries 0..31 by one slot & bump ctSeed + call AnimatePalette
    a.lwz(3, kCtLiveOff, 2); a.lwz(31, 0, 3); // *ctLiveH
    a.lwz(3, 8, 31); a.stw(3, kTmpEntOff, 2);
    a.lwz(3, 12, 31); a.stw(3, static_cast<int16_t>(kTmpEntOff + 4), 2);
    a.addi(3, 31, 16); a.addi(4, 31, 8); a.li(5, (kPalN - 1) * 8);
    a.callTVector(impOff(41)); // BlockMove
    a.lwz(3, kTmpEntOff, 2); a.stw(3, static_cast<int16_t>(8 + (kPalN - 1) * 8), 31);
    a.lwz(3, static_cast<int16_t>(kTmpEntOff + 4), 2); a.stw(3, static_cast<int16_t>(8 + (kPalN - 1) * 8 + 4), 31);
    a.lwz(3, 0, 31); a.addi(3, 3, 1); a.stw(3, 0, 31); // bump ctSeed
    a.addi(29, 29, 1); a.andi_(29, 29, static_cast<uint16_t>(kPalN - 1));
    a.mr(3, 20); a.lwz(4, kCtDblOff, 2); a.mr(5, 29); a.li(6, 16); a.li(7, kPalN);
    a.callTVector(impOff(40)); // AnimatePalette(win, ctDblH, shift, 16, 32)
    a.b("blit_strip");

    a.label("do_goaway");
    a.lwz(3, kHitOff, 2); a.lwz(4, kEvtOff + 10, 2); a.callTVector(impOff(45));
    a.cmpwi(3, 0); a.bne("do_exit"); a.b("ev_loop");
    a.label("do_key");
    a.lwz(3, kEvtOff + 2, 2); a.andi_(3, 3, 0xFFu);
    a.cmpwi(3, 'q'); a.beq("do_exit");
    a.cmpwi(3, 27);  a.beq("do_exit");
    a.cmpwi(3, 'p'); a.beq("step_cycle");
    a.cmpwi(3, 'P'); a.beq("step_cycle");
    a.cmpwi(3, 'c'); a.beq("tog_cycle");
    a.cmpwi(3, 'C'); a.beq("tog_cycle");
    a.b("ev_loop");
    a.label("tog_cycle");
    a.lwz(3, kCycleOff, 2); a.li(4, 1);
    a.cmpwi(3, 0); a.beq("tc_set"); a.li(4, 0); a.label("tc_set");
    a.stw(4, kCycleOff, 2); a.b("ev_loop");
    a.label("do_exit");
    a.lwz(3, kStarOff, 2); a.callTVector(impOff(25)); // KillPoly
    a.callTVector(impOff(46)); a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("QuickDraw (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// Built-in PowerPC 60 FPS Bouncing Color Spheres Demo
bool buildBouncePPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    const std::vector<std::pair<const char*, uint8_t>> imps = {
        {"InitGraf", kPEFTVectorSymbol},      // 0
        {"InitFonts", kPEFTVectorSymbol},     // 1
        {"InitWindows", kPEFTVectorSymbol},   // 2
        {"InitMenus", kPEFTVectorSymbol},     // 3
        {"InitCursor", kPEFTVectorSymbol},    // 4
        {"NewCWindow", kPEFTVectorSymbol},    // 5
        {"SetPort", kPEFTVectorSymbol},       // 6
        {"SetRect", kPEFTVectorSymbol},       // 7
        {"EraseRect", kPEFTVectorSymbol},     // 8
        {"PaintOval", kPEFTVectorSymbol},     // 9
        {"FrameOval", kPEFTVectorSymbol},     // 10
        {"RGBForeColor", kPEFTVectorSymbol},  // 11
        {"WaitNextEvent", kPEFTVectorSymbol}, // 12
        {"FindWindow", kPEFTVectorSymbol},    // 13
        {"DragWindow", kPEFTVectorSymbol},    // 14
        {"TrackGoAway", kPEFTVectorSymbol},   // 15
        {"ExitToShell", kPEFTVectorSymbol},   // 16
        {"qd", kPEFDataSymbol},               // 17
    };
    auto impOff = [](int i) -> int16_t { return static_cast<int16_t>(8 + i * 4); };

    constexpr int16_t kEvtOff = 128, kRectOff = 144, kHitOff = 152, kRgbOff = 160;
    std::vector<uint8_t> data(192, 0);
    auto putRgb = [&](int16_t off, uint16_t r, uint16_t g, uint16_t b) {
        data[off] = r >> 8; data[off+1] = r & 0xFF;
        data[off+2] = g >> 8; data[off+3] = g & 0xFF;
        data[off+4] = b >> 8; data[off+5] = b & 0xFF;
    };
    putRgb(kRgbOff + 0,  0x0000, 0x0000, 0x0000);
    putRgb(kRgbOff + 8,  0x2222, 0x6666, 0xEEEE);
    putRgb(kRgbOff + 16, 0xEEEE, 0x3333, 0x4444);
    int16_t sTitle = static_cast<int16_t>(data.size());
    std::string title = "Bounce (PowerPC Native)";
    data.push_back(static_cast<uint8_t>(title.size()));
    data.insert(data.end(), title.begin(), title.end());
    data.push_back(0);
    while (data.size() & 3u) data.push_back(0);

    // r20=win, r21=x1, r22=y1, r23=qd, r24=vx1, r25=vy1, r26=x2, r27=y2, r28=vx2, r29=vy2
    PPCAsm a;
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -128, 1);
    a.lwz(23, impOff(17), 2);
    a.addi(3, 23, 202); a.callTVector(impOff(0));
    a.callTVector(impOff(1)); a.callTVector(impOff(2));
    a.callTVector(impOff(3)); a.callTVector(impOff(4));
    a.addi(3, 2, kRectOff); a.li(4, 90); a.li(5, 64); a.li(6, 490); a.li(7, 364);
    a.callTVector(impOff(7));
    a.li(3, 0); a.addi(4, 2, kRectOff); a.addi(5, 2, sTitle);
    a.li(6, 1); a.li(7, 0); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(5)); a.mr(20, 3); a.callTVector(impOff(6));

    a.li(21, 60);  a.li(22, 50);  a.li(24, 4);  a.li(25, 3);
    a.li(26, 260); a.li(27, 170); a.li(28, -3); a.li(29, 4);

    a.label("frame");
    a.mr(3, 20); a.callTVector(impOff(6));
    a.addi(3, 2, kRectOff); a.li(4, 0); a.li(5, 0); a.li(6, 400); a.li(7, 300);
    a.callTVector(impOff(7)); a.addi(3, 2, kRectOff); a.callTVector(impOff(8));

    auto stepAndDrawBall = [&](uint32_t rx, uint32_t ry, uint32_t rvx, uint32_t rvy, int16_t rgbOff, const std::string& pfx) {
        a.add(rx, rx, rvx); a.add(ry, ry, rvy);
        a.cmpwi(rx, 4);   a.bge(pfx + "x0"); a.neg(rvx, rvx); a.li(rx, 4);   a.label(pfx + "x0");
        a.cmpwi(rx, 356); a.ble(pfx + "x1"); a.neg(rvx, rvx); a.li(rx, 356); a.label(pfx + "x1");
        a.cmpwi(ry, 4);   a.bge(pfx + "y0"); a.neg(rvy, rvy); a.li(ry, 4);   a.label(pfx + "y0");
        a.cmpwi(ry, 256); a.ble(pfx + "y1"); a.neg(rvy, rvy); a.li(ry, 256); a.label(pfx + "y1");
        a.addi(3, 2, static_cast<int16_t>(kRgbOff + rgbOff)); a.callTVector(impOff(11));
        a.addi(3, 2, kRectOff); a.mr(4, rx); a.mr(5, ry); a.addi(6, rx, 40); a.addi(7, ry, 40);
        a.callTVector(impOff(7)); a.addi(3, 2, kRectOff); a.callTVector(impOff(9));
        a.addi(3, 2, kRgbOff); a.callTVector(impOff(11));
        a.addi(3, 2, kRectOff); a.callTVector(impOff(10));
    };
    stepAndDrawBall(21, 22, 24, 25, 8,  "b1_");
    stepAndDrawBall(26, 27, 28, 29, 16, "b2_");

    a.li(3, -1); a.addi(4, 2, kEvtOff); a.li(5, 1); a.li(6, 0);
    a.callTVector(impOff(12));
    a.cmpwi(3, 0); a.beq("frame");
    a.lhz(3, kEvtOff, 2);
    a.cmpwi(3, 3); a.beq("do_key");
    a.cmpwi(3, 1); a.bne("frame");
    a.lwz(3, kEvtOff + 10, 2); a.addi(4, 2, kHitOff); a.callTVector(impOff(13));
    a.cmpwi(3, 6); a.beq("do_goaway");
    a.cmpwi(3, 4); a.bne("frame");
    a.lwz(3, kHitOff, 2); a.lwz(4, kEvtOff + 10, 2); a.addi(5, 23, 86);
    a.callTVector(impOff(14)); a.b("frame");
    a.label("do_goaway");
    a.lwz(3, kHitOff, 2); a.lwz(4, kEvtOff + 10, 2); a.callTVector(impOff(15));
    a.cmpwi(3, 0); a.bne("do_exit"); a.b("frame");
    a.label("do_key");
    a.lwz(3, kEvtOff + 2, 2); a.andi_(3, 3, 0xFFu);
    a.cmpwi(3, 'q'); a.beq("do_exit");
    a.cmpwi(3, 27);  a.beq("do_exit");
    a.b("frame");
    a.label("do_exit");
    a.callTVector(impOff(16)); a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("Bounce (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// =========================================================================
// Built-in Iconic 1994 Power Macintosh Flagship: Graphing Calculator (PPC)!
// Genuine 32-bit Big-Endian PowerPC IEEE-754 FPU + MathLib 3D Shaded Surface
// (Ripple z=sin(r)/r, Waves sin(x)*cos(y), Saddle (x^2-y^2)/2, 2D Plot)
// with Painter's-order shaded facets, 3D axes, mouse-drag rotation & Auto-Spin!
// =========================================================================
bool buildGraphingCalcPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    const std::vector<std::pair<const char*, uint8_t>> imps = {
        {"InitGraf",       kPEFTVectorSymbol}, // 0
        {"InitFonts",      kPEFTVectorSymbol}, // 1
        {"InitWindows",    kPEFTVectorSymbol}, // 2
        {"InitMenus",      kPEFTVectorSymbol}, // 3
        {"InitCursor",     kPEFTVectorSymbol}, // 4
        {"NewMenu",        kPEFTVectorSymbol}, // 5
        {"AppendMenu",     kPEFTVectorSymbol}, // 6
        {"InsertMenu",     kPEFTVectorSymbol}, // 7
        {"DrawMenuBar",    kPEFTVectorSymbol}, // 8
        {"MenuSelect",     kPEFTVectorSymbol}, // 9
        {"MenuKey",        kPEFTVectorSymbol}, // 10
        {"HiliteMenu",     kPEFTVectorSymbol}, // 11
        {"NewCWindow",     kPEFTVectorSymbol}, // 12
        {"SetPort",        kPEFTVectorSymbol}, // 13
        {"SetRect",        kPEFTVectorSymbol}, // 14
        {"EraseRect",      kPEFTVectorSymbol}, // 15
        {"PaintRect",      kPEFTVectorSymbol}, // 16
        {"FrameRect",      kPEFTVectorSymbol}, // 17
        {"PaintRoundRect", kPEFTVectorSymbol}, // 18
        {"FrameRoundRect", kPEFTVectorSymbol}, // 19
        {"MoveTo",         kPEFTVectorSymbol}, // 20
        {"LineTo",         kPEFTVectorSymbol}, // 21
        {"PenSize",        kPEFTVectorSymbol}, // 22
        {"RGBForeColor",   kPEFTVectorSymbol}, // 23
        {"TextFont",       kPEFTVectorSymbol}, // 24
        {"TextSize",       kPEFTVectorSymbol}, // 25
        {"DrawString",     kPEFTVectorSymbol}, // 26
        {"PaintPoly",      kPEFTVectorSymbol}, // 27
        {"FramePoly",      kPEFTVectorSymbol}, // 28
        {"NewPtr",         kPEFTVectorSymbol}, // 29
        {"NewHandle",      kPEFTVectorSymbol}, // 30
        {"WaitNextEvent",  kPEFTVectorSymbol}, // 31
        {"BeginUpdate",    kPEFTVectorSymbol}, // 32
        {"EndUpdate",      kPEFTVectorSymbol}, // 33
        {"FindWindow",     kPEFTVectorSymbol}, // 34
        {"GlobalToLocal",  kPEFTVectorSymbol}, // 35
        {"DragWindow",     kPEFTVectorSymbol}, // 36
        {"TrackGoAway",    kPEFTVectorSymbol}, // 37
        {"TrackBox",       kPEFTVectorSymbol}, // 38
        {"ZoomWindow",     kPEFTVectorSymbol}, // 39
        {"GetMouse",       kPEFTVectorSymbol}, // 40
        {"Button",         kPEFTVectorSymbol}, // 41
        {"ExitToShell",    kPEFTVectorSymbol}, // 42
        {"sin",            kPEFTVectorSymbol}, // 43
        {"cos",            kPEFTVectorSymbol}, // 44
        {"sqrt",           kPEFTVectorSymbol}, // 45
        {"exp",            kPEFTVectorSymbol}, // 46
        {"sprintf",        kPEFTVectorSymbol}, // 47
        {"strlen",         kPEFTVectorSymbol}, // 48
        {"Microseconds",   kPEFTVectorSymbol}, // 49
        {"qd",             kPEFDataSymbol},    // 50
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    constexpr int16_t kGridN     = 20;   // 20x20 = 400 shaded 3D quads, 21x21 = 441 vertices!
    constexpr int16_t kVtxStride = 21;
    constexpr int16_t kToolbarH  = 32;
    constexpr int16_t kStatusH   = 22;

    // RTOC Data Layout (all doubles 8-byte aligned; fits comfortably in <2.2 KB)
    constexpr int16_t kYawOff         = 224;
    constexpr int16_t kPitchOff       = 232;
    constexpr int16_t kCosYOff        = 240;
    constexpr int16_t kSinYOff        = 248;
    constexpr int16_t kCosPOff        = 256;
    constexpr int16_t kSinPOff        = 264;
    constexpr int16_t kCenterXOff     = 272;
    constexpr int16_t kCenterYOff     = 280;
    constexpr int16_t kFocalOff       = 288;
    constexpr int16_t kSpinStepOff    = 296;
    constexpr int16_t kDragScaleXOff  = 304;
    constexpr int16_t kDragScaleYOff  = 312;
    constexpr int16_t kPitchMinOff    = 320;
    constexpr int16_t kPitchMaxOff    = 328;
    constexpr int16_t kRadToDegOff    = 336;
    constexpr int16_t kTwoPiOff       = 344;
    constexpr int16_t kZeroOff        = 352;
    constexpr int16_t kHalfOff        = 360;
    constexpr int16_t kQuarterOff     = 368;
    constexpr int16_t kCamDistOff     = 376;
    constexpr int16_t kDomainMinOff   = 384;
    constexpr int16_t kDomainStepOff  = 392;
    constexpr int16_t kEpsOff         = 400;
    constexpr int16_t kRippleAmpOff   = 408;
    constexpr int16_t kWaveFreqOff    = 416;
    constexpr int16_t kWaveAmpOff     = 424;
    constexpr int16_t kSaddleScaleOff = 432;
    constexpr int16_t kColorBiasOff   = 440;
    constexpr int16_t kColorScaleOff  = 448;
    constexpr int16_t kLightScaleOff  = 456;
    constexpr int16_t kPlotMinXOff    = 464;
    constexpr int16_t kPlotStepXOff   = 472;
    constexpr int16_t kThreeOff       = 480;
    constexpr int16_t kPlotAmpYOff    = 488;
    constexpr int16_t kPlotScaleXOff  = 496;
    constexpr int16_t kIntBiasOff     = 504;
    constexpr int16_t kIntTmpOff      = 512;
    constexpr int16_t kFctTmpOff      = 520;
    constexpr int16_t kAxisLenOff     = 528;
    constexpr int16_t kAxisZLenOff    = 536;
    constexpr int16_t kInitYawOff     = 544;
    constexpr int16_t kInitPitchOff   = 552;
    constexpr int16_t kFocalScaleOff  = 560;
    constexpr int16_t kNudgeYawOff    = 568;
    constexpr int16_t kNudgePitchOff  = 576;

    constexpr int16_t kEvtOff         = 592; // 16B
    constexpr int16_t kRectOff        = 608; // 8B
    constexpr int16_t kPtOff          = 616; // 4B
    constexpr int16_t kHitWinOff      = 620; // 4B
    constexpr int16_t kT0Off          = 624; // 8B
    constexpr int16_t kT1Off          = 632; // 8B
    constexpr int16_t kLastDragXOff   = 640; // 4B
    constexpr int16_t kLastDragYOff   = 644; // 4B
    constexpr int16_t kAxisOriginOff  = 648; // 4B packed Point
    constexpr int16_t kIxStartOff     = 652; // 4B
    constexpr int16_t kIxStepOff      = 656; // 4B
    constexpr int16_t kIyStartOff     = 660; // 4B
    constexpr int16_t kIyStepOff      = 664; // 4B
    constexpr int16_t kHudBufOff      = 672; // 128B Pascal string
    constexpr int16_t kPalOff         = 800; // 64 x 8B = 512B smooth height+lighting gradient

    constexpr int16_t kColBgOff        = 1312;
    constexpr int16_t kColToolbarOff   = 1320;
    constexpr int16_t kColWireOff      = 1328;
    constexpr int16_t kColBtnActiveOff = 1336;
    constexpr int16_t kColWhiteOff     = 1344;
    constexpr int16_t kColBlackOff     = 1352;
    constexpr int16_t kColGridOff      = 1360;
    constexpr int16_t kColAxisXOff     = 1368;
    constexpr int16_t kColAxisYOff     = 1376;
    constexpr int16_t kColAxisZOff     = 1384;
    constexpr int16_t kColCurve2DOff   = 1392;
    constexpr int16_t kColBtnFillOff   = 1400;
    constexpr int16_t kColHairlineOff  = 1408;

    std::vector<uint8_t> data(1416, 0);
    auto putDouble = [&](int16_t off, double v) {
        uint64_t b = 0; std::memcpy(&b, &v, 8);
        for (int i = 0; i < 8; ++i) {
            data[static_cast<size_t>(off + i)] = static_cast<uint8_t>((b >> (56 - i * 8)) & 0xFFu);
        }
    };
    auto putU32 = [&](int16_t off, uint32_t v) {
        data[static_cast<size_t>(off + 0)] = static_cast<uint8_t>((v >> 24) & 0xFFu);
        data[static_cast<size_t>(off + 1)] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        data[static_cast<size_t>(off + 2)] = static_cast<uint8_t>((v >> 8)  & 0xFFu);
        data[static_cast<size_t>(off + 3)] = static_cast<uint8_t>(v & 0xFFu);
    };
    auto putRGB = [&](int16_t off, uint8_t r, uint8_t g, uint8_t b) {
        uint16_t r16 = static_cast<uint16_t>(r * 257u);
        uint16_t g16 = static_cast<uint16_t>(g * 257u);
        uint16_t b16 = static_cast<uint16_t>(b * 257u);
        data[static_cast<size_t>(off + 0)] = static_cast<uint8_t>(r16 >> 8);
        data[static_cast<size_t>(off + 1)] = static_cast<uint8_t>(r16 & 0xFFu);
        data[static_cast<size_t>(off + 2)] = static_cast<uint8_t>(g16 >> 8);
        data[static_cast<size_t>(off + 3)] = static_cast<uint8_t>(g16 & 0xFFu);
        data[static_cast<size_t>(off + 4)] = static_cast<uint8_t>(b16 >> 8);
        data[static_cast<size_t>(off + 5)] = static_cast<uint8_t>(b16 & 0xFFu);
    };

    putDouble(kYawOff,         0.62);
    putDouble(kPitchOff,       0.48);
    putDouble(kInitYawOff,     0.62);
    putDouble(kInitPitchOff,   0.48);
    putDouble(kSpinStepOff,    0.045);
    putDouble(kDragScaleXOff,  0.014);
    putDouble(kDragScaleYOff,  0.011);
    putDouble(kPitchMinOff,    0.14);
    putDouble(kPitchMaxOff,    1.36);
    putDouble(kRadToDegOff,    57.29577951308232);
    putDouble(kTwoPiOff,       6.283185307179586);
    putDouble(kZeroOff,        0.0);
    putDouble(kHalfOff,        0.5);
    putDouble(kQuarterOff,     0.25);
    putDouble(kCamDistOff,     18.5);
    putDouble(kDomainMinOff,  -6.5);
    putDouble(kDomainStepOff,  13.0 / static_cast<double>(kGridN));
    putDouble(kEpsOff,         0.0001);
    putDouble(kRippleAmpOff,   3.2);
    putDouble(kWaveFreqOff,    0.58);
    putDouble(kWaveAmpOff,     1.8);
    putDouble(kSaddleScaleOff, 0.056);
    putDouble(kColorBiasOff,   24.0);
    putDouble(kColorScaleOff,  13.5);
    putDouble(kLightScaleOff,  0.55);
    putDouble(kPlotMinXOff,   -6.283185307179586);
    putDouble(kPlotStepXOff,   12.566370614359172 / 220.0);
    putDouble(kThreeOff,       3.0);
    putDouble(kPlotAmpYOff,    105.0);
    putDouble(kPlotScaleXOff,  46.0);
    putDouble(kAxisLenOff,     8.4);
    putDouble(kAxisZLenOff,    4.6);
    putDouble(kFocalScaleOff,  1.04);
    putDouble(kNudgeYawOff,    0.12);
    putDouble(kNudgePitchOff,  0.08);
    putU32(kIntBiasOff + 0, 0x43300000u);
    putU32(kIntBiasOff + 4, 0x80000000u);
    putU32(kIntTmpOff + 0,  0x43300000u);

    // Populate 64-entry vibrant PowerMac NuCalc elevation+lighting gradient palette!
    struct Stop { double t; uint8_t r, g, b; };
    const Stop stops[] = {
        {0.00,  22,  34, 122}, // Deep midnight royal indigo (low troughs)
        {0.20,  28, 108, 214}, // Electric sapphire blue
        {0.40,  24, 194, 208}, // Luminous cyan-teal
        {0.58,  52, 218, 118}, // Crisp emerald green
        {0.75, 246, 206,  38}, // Warm goldenrod
        {0.90, 252,  98,  42}, // Vivid coral-vermilion
        {1.00, 255, 224, 244}, // Specular radiant peak highlight
    };
    for (int i = 0; i < 64; ++i) {
        double t = static_cast<double>(i) / 63.0;
        size_t s = 0;
        while (s + 2 < sizeof(stops) / sizeof(stops[0]) && t > stops[s + 1].t) ++s;
        double f = (t - stops[s].t) / std::max(1e-6, stops[s + 1].t - stops[s].t);
        f = std::clamp(f, 0.0, 1.0);
        uint8_t r = static_cast<uint8_t>(std::round(stops[s].r + (stops[s + 1].r - stops[s].r) * f));
        uint8_t g = static_cast<uint8_t>(std::round(stops[s].g + (stops[s + 1].g - stops[s].g) * f));
        uint8_t b = static_cast<uint8_t>(std::round(stops[s].b + (stops[s + 1].b - stops[s].b) * f));
        putRGB(static_cast<int16_t>(kPalOff + i * 8), r, g, b);
    }

    putRGB(kColBgOff,         16,  22,  38);
    putRGB(kColToolbarOff,   234, 234, 238);
    putRGB(kColWireOff,       18,  28,  48);
    putRGB(kColBtnActiveOff,  36,  98, 206);
    putRGB(kColWhiteOff,     255, 255, 255);
    putRGB(kColBlackOff,       0,   0,   0);
    putRGB(kColGridOff,       38,  54,  84);
    putRGB(kColAxisXOff,     112, 184, 255);
    putRGB(kColAxisYOff,      96, 236, 168);
    putRGB(kColAxisZOff,     255, 218,  92);
    putRGB(kColCurve2DOff,    56, 240, 255);
    putRGB(kColBtnFillOff,   250, 250, 252);
    putRGB(kColHairlineOff,  120, 124, 134);

    auto addPStr = [&](const std::string& s) -> int16_t {
        int16_t off = static_cast<int16_t>(data.size());
        size_t n = std::min<size_t>(s.size(), 255);
        data.push_back(static_cast<uint8_t>(n));
        data.insert(data.end(), s.begin(), s.begin() + static_cast<ptrdiff_t>(n));
        data.push_back(0);
        while (data.size() & 3u) data.push_back(0);
        return off;
    };
    auto addCStr = [&](const std::string& s) -> int16_t {
        int16_t off = static_cast<int16_t>(data.size());
        data.insert(data.end(), s.begin(), s.end());
        data.push_back(0);
        while (data.size() & 3u) data.push_back(0);
        return off;
    };

    int16_t sTitle    = addPStr("Graphing Calculator (PowerPC 3D FPU)");
    int16_t sMApple   = addPStr("\x14");
    int16_t sMAppleIt = addPStr("About Graphing Calculator (PPC)...");
    int16_t sMFile    = addPStr("File");
    int16_t sMFileIt  = addPStr("Reset View/R;-;Quit/Q");
    int16_t sMEq      = addPStr("Equation");
    int16_t sMEqIt    = addPStr("Ripple: z=sin(r)/r/1;Waves: sin(x)*cos(y)/2;Saddle: (x^2-y^2)/2/3;2D Plot: sin(x)+0.5cos(3x)/4");
    int16_t sMView    = addPStr("View");
    int16_t sMViewIt  = addPStr("Toggle Auto-Spin/S;Reset Angles/R");

    int16_t sBRipple  = addPStr("1:Ripple");
    int16_t sBWaves   = addPStr("2:Waves");
    int16_t sBSaddle  = addPStr("3:Saddle");
    int16_t sB2D      = addPStr("4:2D Plot");
    int16_t sBSpin    = addPStr("Spin");
    int16_t sBReset   = addPStr("Reset");
    int16_t sAxisX    = addPStr("X");
    int16_t sAxisY    = addPStr("Y");
    int16_t sAxisZ    = addPStr("Z");
    int16_t sPlotLbl  = addPStr("2D Plot: y = sin(x) + 0.5*cos(3x)");

    int16_t cEq0      = addCStr("z = sin(r)/r");
    int16_t cEq1      = addCStr("z = sin(x)*cos(y)");
    int16_t cEq2      = addCStr("z = (x^2 - y^2)/2");
    int16_t cEq3      = addCStr("y = sin(x) + 0.5*cos(3x)");
    int16_t cOn       = addCStr("ON");
    int16_t cOff      = addCStr("OFF");
    int16_t cHudFmt   = addCStr("%s  |  Yaw:%d deg  Pitch:%d deg  |  Spin:%s  |  %dms (%d FPS)  |  Drag to Rotate");

    // Emit genuine 32-bit Big-Endian PowerPC FPU + QuickDraw code!
    // Non-volatile register map:
    //   r16 = dragging (0/1), r17 = autoSpin (0/1), r18 = eqMode (0..3)
    //   r19 = vtxBase (441 * 16B on heap), r20 = winPtr, r21 = winW, r22 = winH
    //   r23 = qdBase, r24 = polyH (reusable 30B Polygon Handle)
    PPCAsm a;
    a.mflr(0);
    a.stw(0, 8, 1);
    a.stwu(1, -128, 1);

    // Helper: signed 32-bit int in reg `rIn` -> IEEE-754 double in `fOut` (uses scratch `rTmp`, `fBias`)
    auto emitIntToDouble = [&](uint32_t fOut, uint32_t rIn, uint32_t rTmp, uint32_t fBias) {
        a.xoris(rTmp, rIn, 0x8000u);
        a.stw(rTmp, static_cast<int16_t>(kIntTmpOff + 4), 2);
        a.lfd(fOut, kIntTmpOff, 2);
        a.fsub(fOut, fOut, fBias);
    };
    // Helper: IEEE-754 double in `fIn` -> signed 32-bit int in `rOut` via genuine PPC `fctiwz`!
    auto emitDoubleToInt = [&](uint32_t rOut, uint32_t fIn, uint32_t fTmp) {
        a.fctiwz(fTmp, fIn);
        a.stfd(fTmp, kFctTmpOff, 2);
        a.lwz(rOut, static_cast<int16_t>(kFctTmpOff + 4), 2);
    };

    // Toolbox Init
    a.lwz(23, impOff(50), 2); // qdBase
    a.addi(3, 23, 202);
    a.callTVector(impOff(0)); // InitGraf
    a.callTVector(impOff(1)); // InitFonts
    a.callTVector(impOff(2)); // InitWindows
    a.callTVector(impOff(3)); // InitMenus
    a.callTVector(impOff(4)); // InitCursor

    auto addMenu = [&](int16_t id, int16_t titleOff, int16_t itemsOff) {
        a.li(3, id); a.addi(4, 2, titleOff); a.callTVector(impOff(5));
        a.mr(29, 3);
        a.addi(4, 2, itemsOff); a.callTVector(impOff(6));
        a.mr(3, 29); a.li(4, 0); a.callTVector(impOff(7));
    };
    addMenu(128, sMApple, sMAppleIt);
    addMenu(129, sMFile,  sMFileIt);
    addMenu(130, sMEq,    sMEqIt);
    addMenu(131, sMView,  sMViewIt);
    a.callTVector(impOff(8)); // DrawMenuBar

    // Allocate vertex buffer (441 * 16 = 7056 -> 7168 B) and reusable 5-point Polygon Handle (30 B)
    a.li(3, 7168); a.callTVector(impOff(29)); // NewPtr
    a.mr(19, 3);
    a.li(3, 30);   a.callTVector(impOff(30)); // NewHandle
    a.mr(24, 3);

    // Compute centered window geometry from qd.screenBits.bounds
    a.lha(29, 92, 23); // screenW
    a.lha(30, 90, 23); // screenH
    a.addi(21, 29, -40);
    a.addi(22, 30, -64);
    a.cmpwi(21, 760); a.ble("gc_w_ok"); a.li(21, 760); a.label("gc_w_ok");
    a.cmpwi(22, 540); a.ble("gc_h_ok"); a.li(22, 540); a.label("gc_h_ok");

    a.subf(3, 21, 29); a.srwi(3, 3, 1); // left = (screenW - winW)/2
    a.mr(4, 3);
    a.li(5, 44);
    a.add(6, 3, 21);
    a.addi(7, 22, 44);
    a.addi(3, 2, kRectOff);
    a.callTVector(impOff(14)); // SetRect

    a.li(3, 0); a.addi(4, 2, kRectOff); a.addi(5, 2, sTitle);
    a.li(6, 1); a.li(7, 8); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(12)); // NewCWindow
    a.mr(20, 3);
    a.callTVector(impOff(13)); // SetPort(winPtr)

    // Initialize reusable Polygon header: size = 30, bbox = {0, 0, winH, winW}
    a.lwz(3, 0, 24); // *polyH
    a.li(4, 30); a.sth(4, 0, 3);
    a.li(4, 0);  a.sth(4, 2, 3); a.sth(4, 4, 3);
    a.sth(22, 6, 3); a.sth(21, 8, 3);

    a.li(16, 0); // dragging = 0
    a.li(17, 1); // autoSpin = 1 (live smooth rotation!)
    a.li(18, 0); // eqMode = 0 (Ripple: z = sin(r)/r)

    // =========================================================================
    // RENDER FRAME (3D Shaded Heightfield OR 2D Plot + Chrome + HUD)
    // =========================================================================
    a.label("render_frame");
    a.addi(3, 2, kT0Off); a.callTVector(impOff(49)); // Microseconds(&t0)
    a.mr(3, 20); a.callTVector(impOff(13));          // SetPort(winPtr)

    // Compute dynamic centerX = winW / 2, centerY = kToolbarH + (winH - kToolbarH - kStatusH)/2 + 12,
    // focal = (winH - kToolbarH - kStatusH) * 1.22
    a.lfd(28, kIntBiasOff, 2);
    a.srwi(3, 21, 1);
    emitIntToDouble(14, 3, 4, 28);
    a.stfd(14, kCenterXOff, 2);

    a.addi(3, 22, static_cast<int16_t>(-(kToolbarH + kStatusH))); // vpH
    a.srwi(4, 3, 1);
    a.addi(4, 4, static_cast<int16_t>(kToolbarH - 6));
    emitIntToDouble(15, 4, 5, 28);
    a.stfd(15, kCenterYOff, 2);

    emitIntToDouble(16, 3, 5, 28);
    a.lfd(17, kFocalScaleOff, 2);
    a.fmul(16, 16, 17);
    a.stfd(16, kFocalOff, 2);

    // Clear dark workstation viewport (0, kToolbarH, winW, winH - kStatusH)
    a.addi(3, 2, kColBgOff); a.callTVector(impOff(23)); // RGBForeColor(bg)
    a.addi(3, 2, kRectOff); a.li(4, 0); a.li(5, kToolbarH); a.mr(6, 21); a.addi(7, 22, -kStatusH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(16)); // PaintRect

    // Branch to 2D Plot if eqMode == 3
    a.cmpwi(18, 3);
    a.beq("render_2d_plot");

    // ---- 3D TRIG PRECOMPUTATION via MathLib sin() & cos() ----
    a.lfd(1, kYawOff, 2);   a.callTVector(impOff(44)); a.stfd(1, kCosYOff, 2); // cos(yaw)
    a.lfd(1, kYawOff, 2);   a.callTVector(impOff(43)); a.stfd(1, kSinYOff, 2); // sin(yaw)
    a.lfd(1, kPitchOff, 2); a.callTVector(impOff(44)); a.stfd(1, kCosPOff, 2); // cos(pitch)
    a.lfd(1, kPitchOff, 2); a.callTVector(impOff(43)); a.stfd(1, kSinPOff, 2); // sin(pitch)

    // Helper lambda to project 3D point (fX, fY, fZ) into packed Mac Point (rSx, rSy) using non-volatile FPRs:
    // Requires: f14=cosY, f15=sinY, f16=cosP, f17=sinP, f18=centerX, f19=centerY, f20=focal, f21=camDist
    auto emitProject3D = [&](uint32_t fX, uint32_t fY, uint32_t fZ, uint32_t rOutX, uint32_t rOutY) {
        // rx = x*cosY - y*sinY
        a.fmul(6, fX, 14);
        a.fmul(7, fY, 15);
        a.fsub(6, 6, 7);        // f6 = rx
        // ry = x*sinY + y*cosY
        a.fmul(7, fX, 15);
        a.fmadd(7, fY, 14, 7);  // f7 = ry
        // depth = ry*cosP - z*sinP
        a.fmul(8, 7, 16);
        a.fmul(9, fZ, 17);
        a.fsub(8, 8, 9);        // f8 = depth
        // sy3d = z*cosP + ry*sinP
        a.fmul(9, fZ, 16);
        a.fmadd(9, 7, 17, 9);   // f9 = sy3d
        // persp = focal / (camDist + depth)
        a.fadd(10, 21, 8);
        a.fdiv(10, 20, 10);     // f10 = persp
        // sx = centerX + rx * persp; sy = centerY - sy3d * persp
        a.fmadd(11, 6, 10, 18); // f11 = sx
        a.fmul(12, 9, 10);
        a.fsub(12, 19, 12);     // f12 = sy
        emitDoubleToInt(rOutX, 11, 13);
        emitDoubleToInt(rOutY, 12, 13);
    };

    // Load projection constants into non-volatile FPRs f14..f21
    a.lfd(14, kCosYOff,    2);
    a.lfd(15, kSinYOff,    2);
    a.lfd(16, kCosPOff,    2);
    a.lfd(17, kSinPOff,    2);
    a.lfd(18, kCenterXOff, 2);
    a.lfd(19, kCenterYOff, 2);
    a.lfd(20, kFocalOff,   2);
    a.lfd(21, kCamDistOff, 2);

    // Draw projected 3D coordinate axes (Origin -> +X, +Y, +Z) cleanly behind/around surface!
    a.lfd(2, kZeroOff, 2);
    emitProject3D(2, 2, 2, 25, 26); // Origin -> (r25=ox, r26=oy)
    a.sth(26, kAxisOriginOff + 0, 2);
    a.sth(25, kAxisOriginOff + 2, 2);
    a.li(3, 3); a.callTVector(impOff(24));  // Geneva
    a.li(3, 12); a.callTVector(impOff(25));

    auto drawAxis = [&](int16_t colOff, int16_t lblOff, int axisKind) {
        a.lfd(2, kZeroOff, 2);
        a.lfd(3, kZeroOff, 2);
        a.lfd(4, kZeroOff, 2);
        if (axisKind == 0) a.lfd(2, kAxisLenOff,  2);
        if (axisKind == 1) a.lfd(3, kAxisLenOff,  2);
        if (axisKind == 2) a.lfd(4, kAxisZLenOff, 2);
        emitProject3D(2, 3, 4, 27, 28);
        a.addi(3, 2, colOff); a.callTVector(impOff(23));
        a.lha(3, kAxisOriginOff + 2, 2); a.lha(4, kAxisOriginOff + 0, 2);
        a.callTVector(impOff(20)); // MoveTo(ox, oy)
        a.mr(3, 27); a.mr(4, 28);
        a.callTVector(impOff(21)); // LineTo(ax, ay)
        a.addi(3, 27, 3); a.addi(4, 28, 3);
        a.callTVector(impOff(20));
        a.addi(3, 2, lblOff); a.callTVector(impOff(26)); // DrawString("X"/"Y"/"Z")
    };
    drawAxis(kColAxisXOff, sAxisX, 0);
    drawAxis(kColAxisYOff, sAxisY, 1);
    drawAxis(kColAxisZOff, sAxisZ, 2);

    // ---- VERTEX EVALUATION & 3D PROJECTION LOOP (21 x 21 = 441 vertices) ----
    // f22 = x, f23 = y, f24 = domainMin, f25 = domainStep
    a.lfd(24, kDomainMinOff,  2);
    a.lfd(25, kDomainStepOff, 2);
    a.mr(27, 19);         // r27 = write ptr into vtxBase
    a.fmr(23, 24);        // f23 = y = -6.5
    a.li(25, 0);          // r25 = iy (0..20)

    a.label("vtx_y_loop");
    a.fmr(22, 24);        // f22 = x = -6.5
    a.li(26, 0);          // r26 = ix (0..20)

    a.label("vtx_x_loop");
    a.cmpwi(18, 0); a.beq("eval_ripple");
    a.cmpwi(18, 1); a.beq("eval_waves");
    // Eq 2: Saddle z = (x^2 - y^2) * 0.056
    a.fmul(2, 22, 22);
    a.fmul(3, 23, 23);
    a.fsub(2, 2, 3);
    a.lfd(3, kSaddleScaleOff, 2);
    a.fmul(26, 2, 3); // f26 = z
    a.b("eval_done");

    a.label("eval_ripple");
    // Eq 0: Ripple z = 3.2 * sin(r) / r, r = sqrt(x^2 + y^2 + 0.0001)
    a.fmul(2, 22, 22);
    a.fmadd(2, 23, 23, 2);
    a.lfd(3, kEpsOff, 2);
    a.fadd(1, 2, 3);
    a.callTVector(impOff(45)); // f1 = sqrt(x^2+y^2+eps)
    a.fmr(27, 1);              // f27 = r (non-volatile across sin!)
    a.callTVector(impOff(43)); // f1 = sin(r)
    a.fdiv(2, 1, 27);
    a.lfd(3, kRippleAmpOff, 2);
    a.fmul(26, 2, 3);          // f26 = z
    a.b("eval_done");

    a.label("eval_waves");
    // Eq 1: Waves z = 1.8 * sin(x * 0.58) * cos(y * 0.58)
    a.lfd(2, kWaveFreqOff, 2);
    a.fmul(1, 22, 2);
    a.callTVector(impOff(43)); // f1 = sin(x*0.58)
    a.fmr(27, 1);
    a.lfd(2, kWaveFreqOff, 2);
    a.fmul(1, 23, 2);
    a.callTVector(impOff(44)); // f1 = cos(y*0.58)
    a.fmul(2, 27, 1);
    a.lfd(3, kWaveAmpOff, 2);
    a.fmul(26, 2, 3);          // f26 = z

    a.label("eval_done");
    // Project (f22=x, f23=y, f26=z) -> (r28=sx, r29=sy) & store packed Point + double z!
    emitProject3D(22, 23, 26, 28, 29);
    a.sth(29, 0, 27);   // Point.v = sy
    a.sth(28, 2, 27);   // Point.h = sx
    a.stfd(26, 8, 27);  // z (double)
    a.addi(27, 27, 16);

    a.fadd(22, 22, 25); // x += step
    a.addi(26, 26, 1);
    a.cmpwi(26, kVtxStride);
    a.blt("vtx_x_loop");

    a.fadd(23, 23, 25); // y += step
    a.addi(25, 25, 1);
    a.cmpwi(25, kVtxStride);
    a.blt("vtx_y_loop");

    // ---- EXACT BACK-TO-FRONT PAINTER'S ORDER QUAD RENDERING (20 x 20 = 400 FACETS) ----
    // Larger x*sinY + y*cosY is farther -> paint farthest quads first!
    a.lfd(1, kZeroOff, 2);
    a.fcmpu(0, 15, 1); // sinY >= 0?
    a.blt("ix_asc");
    a.li(3, kGridN - 1); a.li(4, -1); a.b("ix_set");
    a.label("ix_asc");
    a.li(3, 0);          a.li(4, 1);
    a.label("ix_set");
    a.stw(3, kIxStartOff, 2);
    a.stw(4, kIxStepOff,  2);

    a.fcmpu(0, 14, 1); // cosY >= 0?
    a.blt("iy_asc");
    a.li(3, kGridN - 1); a.li(4, -1); a.b("iy_set");
    a.label("iy_asc");
    a.li(3, 0);          a.li(4, 1);
    a.label("iy_set");
    a.stw(3, kIyStartOff, 2);
    a.stw(4, kIyStepOff,  2);

    // Load shading constants into f22..f25
    a.lfd(22, kQuarterOff,    2);
    a.lfd(23, kColorBiasOff,  2);
    a.lfd(24, kColorScaleOff, 2);
    a.lfd(25, kLightScaleOff, 2);

    a.lwz(25, kIyStartOff, 2); // r25 = iy
    a.li(27, kGridN);          // r27 = outer count

    a.label("quad_y_loop");
    a.lwz(26, kIxStartOff, 2); // r26 = ix
    a.li(28, kGridN);          // r28 = inner count

    a.label("quad_x_loop");
    // Base vertex offset: (iy * 21 + ix) * 16 -> r29 = &vtx(ix, iy)
    a.mulli(3, 25, kVtxStride);
    a.add(3, 3, 26);
    a.slwi(3, 3, 4);
    a.add(29, 19, 3); // r29 = p00; p10 = r29+16; p01 = r29+336; p11 = r29+352 (21*16 = 336!)

    // Copy 4 projected Mac Points into reusable Polygon handle (*r24)
    a.lwz(3, 0, 24);        // r3 = *polyH
    a.lwz(4,   0, 29);      // p00
    a.lwz(5,  16, 29);      // p10
    a.lwz(6, 352, 29);      // p11
    a.lwz(7, 336, 29);      // p01
    a.stw(4, 10, 3);
    a.stw(5, 14, 3);
    a.stw(6, 18, 3);
    a.stw(7, 22, 3);
    a.stw(4, 26, 3);        // close back to p00

    // Compute height + directional slope shading -> palette index [0..63]
    a.lfd(2,   8, 29);      // z00
    a.lfd(3,  24, 29);      // z10
    a.lfd(4, 360, 29);      // z11
    a.lfd(5, 344, 29);      // z01
    a.fadd(6, 2, 3);
    a.fadd(7, 4, 5);
    a.fadd(6, 6, 7);
    a.fmul(6, 6, 22);       // zAvg = (z00+z10+z11+z01)*0.25
    a.fsub(7, 3, 2);        // dx = z10 - z00
    a.fsub(8, 5, 2);        // dy = z01 - z00
    a.fsub(7, 7, 8);        // directional light term = dx - dy
    a.fmadd(6, 7, 25, 6);   // shade = zAvg + 0.55*(dx - dy)
    a.fmadd(6, 6, 24, 23);  // idx = 24.0 + shade * 13.5
    emitDoubleToInt(3, 6, 9);
    a.cmpwi(3, 0);  a.bge("cidx_lo"); a.li(3, 0);  a.label("cidx_lo");
    a.cmpwi(3, 63); a.ble("cidx_hi"); a.li(3, 63); a.label("cidx_hi");
    a.slwi(3, 3, 3); // idx * 8
    a.addi(4, 2, kPalOff);
    a.add(3, 4, 3);
    a.callTVector(impOff(23)); // RGBForeColor(&pal[idx])
    a.mr(3, 24);
    a.callTVector(impOff(27)); // PaintPoly(polyH)

    // Crisp dark wireframe mesh outline
    a.addi(3, 2, kColWireOff);
    a.callTVector(impOff(23));
    a.mr(3, 24);
    a.callTVector(impOff(28)); // FramePoly(polyH)

    a.lwz(4, kIxStepOff, 2);
    a.add(26, 26, 4);
    a.addi(28, 28, -1);
    a.cmpwi(28, 0);
    a.bne("quad_x_loop");

    a.lwz(4, kIyStepOff, 2);
    a.add(25, 25, 4);
    a.addi(27, 27, -1);
    a.cmpwi(27, 0);
    a.bne("quad_y_loop");
    a.b("draw_chrome");

    // =========================================================================
    // 2D PLOT MODE (Eq 3: y = sin(x) + 0.5*cos(3x) with grid, axes & glow curve)
    // =========================================================================
    a.label("render_2d_plot");
    a.addi(3, 2, kColGridOff); a.callTVector(impOff(23));
    // Vertical grid lines every 46 px
    a.li(25, 46);
    a.label("grid_v_loop");
    a.mr(3, 25); a.li(4, kToolbarH); a.callTVector(impOff(20));
    a.mr(3, 25); a.addi(4, 22, -kStatusH); a.callTVector(impOff(21));
    a.addi(25, 25, 46);
    a.cmpw(25, 21);
    a.blt("grid_v_loop");
    // Horizontal grid lines every 44 px
    a.li(25, kToolbarH + 44);
    a.addi(26, 22, -kStatusH);
    a.label("grid_h_loop");
    a.li(3, 0); a.mr(4, 25); a.callTVector(impOff(20));
    a.mr(3, 21); a.mr(4, 25); a.callTVector(impOff(21));
    a.addi(25, 25, 44);
    a.cmpw(25, 26);
    a.blt("grid_h_loop");

    // Bright center X & Y axes
    a.addi(3, 2, kColAxisXOff); a.callTVector(impOff(23));
    a.srwi(25, 21, 1); // cx
    a.addi(26, 22, static_cast<int16_t>(-(kToolbarH + kStatusH)));
    a.srwi(26, 26, 1);
    a.addi(26, 26, kToolbarH); // cy
    a.li(3, 0); a.mr(4, 26); a.callTVector(impOff(20));
    a.mr(3, 21); a.mr(4, 26); a.callTVector(impOff(21));
    a.mr(3, 25); a.li(4, kToolbarH); a.callTVector(impOff(20));
    a.mr(3, 25); a.addi(4, 22, -kStatusH); a.callTVector(impOff(21));

    // Legend label
    a.addi(3, 2, kColWhiteOff); a.callTVector(impOff(23));
    a.li(3, 3); a.callTVector(impOff(24));
    a.li(3, 12); a.callTVector(impOff(25));
    a.li(3, 14); a.li(4, kToolbarH + 18); a.callTVector(impOff(20));
    a.addi(3, 2, sPlotLbl); a.callTVector(impOff(26));

    // Plot smooth 220-segment curve in bold 2px glowing cyan!
    a.addi(3, 2, kColCurve2DOff); a.callTVector(impOff(23));
    a.li(3, 2); a.li(4, 2); a.callTVector(impOff(22)); // PenSize(2, 2)
    a.lfd(18, kCenterXOff,  2);
    a.lfd(19, kCenterYOff,  2);
    a.lfd(22, kPlotMinXOff, 2);  // x = -2*pi
    a.lfd(23, kPlotStepXOff, 2); // dx
    a.lfd(24, kThreeOff,    2);
    a.lfd(25, kHalfOff,     2);
    a.lfd(26, kPlotScaleXOff, 2);
    a.lfd(27, kPlotAmpYOff, 2);
    a.lfd(29, kYawOff,      2);  // live phase offset from yaw!
    a.li(27, 0);                 // sample index 0..220

    a.label("plot2d_loop");
    a.fadd(1, 22, 29);           // x + phase
    a.callTVector(impOff(43));   // sin(x + phase)
    a.fmr(28, 1);
    a.fadd(2, 22, 29);
    a.fmul(1, 2, 24);            // 3*(x + phase)
    a.callTVector(impOff(44));   // cos(3*(x + phase))
    a.fmadd(2, 1, 25, 28);       // y = sin(x+p) + 0.5*cos(3*(x+p))
    a.fmadd(3, 22, 26, 18);      // sx = cx + x * 46.0
    a.fmul(4, 2, 27);
    a.fsub(4, 19, 4);            // sy = cy - y * 105.0
    emitDoubleToInt(28, 3, 9);
    emitDoubleToInt(29, 4, 9);
    a.cmpwi(27, 0);
    a.bne("plot2d_lineto");
    a.mr(3, 28); a.mr(4, 29); a.callTVector(impOff(20)); // MoveTo
    a.b("plot2d_next");
    a.label("plot2d_lineto");
    a.mr(3, 28); a.mr(4, 29); a.callTVector(impOff(21)); // LineTo
    a.label("plot2d_next");
    a.fadd(22, 22, 23);
    a.addi(27, 27, 1);
    a.cmpwi(27, 221);
    a.blt("plot2d_loop");
    a.li(3, 1); a.li(4, 1); a.callTVector(impOff(22)); // restore PenSize(1, 1)

    // =========================================================================
    // TOP PLATINUM TOOLBAR & BOTTOM STATUS HUD (drawn crisp on top!)
    // =========================================================================
    a.label("draw_chrome");
    a.addi(3, 2, kColToolbarOff); a.callTVector(impOff(23));
    a.addi(3, 2, kRectOff); a.li(4, 0); a.li(5, 0); a.mr(6, 21); a.li(7, kToolbarH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(16)); // PaintRect top bar
    a.addi(3, 2, kRectOff); a.li(4, 0); a.addi(5, 22, -kStatusH); a.mr(6, 21); a.mr(7, 22);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRectOff); a.callTVector(impOff(16)); // PaintRect bottom bar

    a.addi(3, 2, kColHairlineOff); a.callTVector(impOff(23));
    a.li(3, 0); a.li(4, kToolbarH); a.callTVector(impOff(20));
    a.mr(3, 21); a.li(4, kToolbarH); a.callTVector(impOff(21));
    a.li(3, 0); a.addi(4, 22, -kStatusH); a.callTVector(impOff(20));
    a.mr(3, 21); a.addi(4, 22, -kStatusH); a.callTVector(impOff(21));

    a.li(3, 3); a.callTVector(impOff(24)); // Geneva
    a.li(3, 12); a.callTVector(impOff(25));

    // Helper: draw toolbar button with active-highlight check against reg `rTest == matchVal`
    auto drawBtn = [&](int16_t l, int16_t r, int16_t lblOff, uint32_t rTest, int16_t matchVal, const std::string& pfx) {
        a.addi(3, 2, kRectOff); a.li(4, l); a.li(5, 5); a.li(6, r); a.li(7, 26);
        a.callTVector(impOff(14));
        if (rTest != 0) {
            a.cmpwi(rTest, matchVal);
            a.bne(pfx + "_off");
            a.addi(3, 2, kColBtnActiveOff); a.callTVector(impOff(23));
            a.addi(3, 2, kRectOff); a.li(4, 8); a.li(5, 8); a.callTVector(impOff(18)); // PaintRoundRect
            a.addi(3, 2, kColBlackOff); a.callTVector(impOff(23));
            a.addi(3, 2, kRectOff); a.li(4, 8); a.li(5, 8); a.callTVector(impOff(19)); // FrameRoundRect
            a.addi(3, 2, kColWhiteOff); a.callTVector(impOff(23));
            a.b(pfx + "_txt");
            a.label(pfx + "_off");
        }
        a.addi(3, 2, kColBtnFillOff); a.callTVector(impOff(23));
        a.addi(3, 2, kRectOff); a.li(4, 8); a.li(5, 8); a.callTVector(impOff(18));
        a.addi(3, 2, kColBlackOff); a.callTVector(impOff(23));
        a.addi(3, 2, kRectOff); a.li(4, 8); a.li(5, 8); a.callTVector(impOff(19));
        a.label(pfx + "_txt");
        a.li(3, static_cast<int16_t>(l + 8)); a.li(4, 20); a.callTVector(impOff(20));
        a.addi(3, 2, lblOff); a.callTVector(impOff(26));
    };
    drawBtn(  8,  82, sBRipple, 18, 0, "b0");
    drawBtn( 88, 160, sBWaves,  18, 1, "b1");
    drawBtn(166, 240, sBSaddle, 18, 2, "b2");
    drawBtn(246, 326, sB2D,     18, 3, "b3");
    drawBtn(340, 398, sBSpin,   17, 1, "b4");
    drawBtn(404, 464, sBReset,   0, 0, "b5");

    // Measure render time & format live HUD status string
    a.addi(3, 2, kT1Off); a.callTVector(impOff(49)); // Microseconds(&t1)
    a.lwz(3, static_cast<int16_t>(kT0Off + 4), 2);
    a.lwz(4, static_cast<int16_t>(kT1Off + 4), 2);
    a.subf(28, 3, 4); // elapsed us
    a.li(5, 1000);
    a.divw(28, 28, 5); // r28 = elapsed ms
    a.cmpwi(28, 1); a.bge("ms_ok"); a.li(28, 1); a.label("ms_ok");
    a.li(5, 1000);
    a.divw(29, 5, 28); // r29 = FPS

    // Yaw & Pitch in degrees via FPU
    a.lfd(1, kYawOff, 2);   a.lfd(2, kRadToDegOff, 2); a.fmul(1, 1, 2); emitDoubleToInt(6, 1, 9); // r6 = yawDeg
    a.lfd(1, kPitchOff, 2); a.lfd(2, kRadToDegOff, 2); a.fmul(1, 1, 2); emitDoubleToInt(7, 1, 9); // r7 = pitchDeg

    // Select equation string -> r5
    a.addi(5, 2, cEq0);
    a.cmpwi(18, 1); a.bne("eqs1"); a.addi(5, 2, cEq1); a.label("eqs1");
    a.cmpwi(18, 2); a.bne("eqs2"); a.addi(5, 2, cEq2); a.label("eqs2");
    a.cmpwi(18, 3); a.bne("eqs3"); a.addi(5, 2, cEq3); a.label("eqs3");

    // Spin ON/OFF -> r8
    a.addi(8, 2, cOff);
    a.cmpwi(17, 0); a.beq("sp_off_s"); a.addi(8, 2, cOn); a.label("sp_off_s");

    // sprintf(&hudBuf[1], cHudFmt, eqStr, yawDeg, pitchDeg, spinStr, ms, fps)
    a.addi(3, 2, static_cast<int16_t>(kHudBufOff + 1));
    a.addi(4, 2, cHudFmt);
    a.mr(9, 28);
    a.mr(10, 29);
    a.callTVector(impOff(47)); // sprintf
    a.addi(3, 2, static_cast<int16_t>(kHudBufOff + 1));
    a.callTVector(impOff(48)); // strlen
    a.cmpwi(3, 120); a.ble("hud_len_ok"); a.li(3, 120); a.label("hud_len_ok");
    a.stb(3, kHudBufOff, 2);

    a.addi(3, 2, kColBlackOff); a.callTVector(impOff(23));
    a.li(3, 8); a.addi(4, 22, -6); a.callTVector(impOff(20));
    a.addi(3, 2, kHudBufOff); a.callTVector(impOff(26)); // DrawString HUD!

    // =========================================================================
    // MAIN EVENT LOOP (Cooperative Drag, Auto-Spin, Buttons, Menus, Hotkeys)
    // =========================================================================
    a.label("ev_loop");
    a.li(3, -1); a.addi(4, 2, kEvtOff); a.li(5, 1); a.li(6, 0);
    a.callTVector(impOff(31)); // WaitNextEvent
    a.cmpwi(3, 0);
    a.beq("ev_idle");

    a.lhz(28, kEvtOff + 0, 2);
    a.cmpwi(28, 1); a.beq("ev_mousedown");
    a.cmpwi(28, 2); a.beq("ev_mouseup");
    a.cmpwi(28, 3); a.beq("ev_keydown");
    a.cmpwi(28, 5); a.beq("ev_keydown");
    a.cmpwi(28, 6); a.beq("ev_update");
    a.b("ev_loop");

    a.label("ev_mouseup");
    a.li(16, 0);
    a.b("ev_loop");

    a.label("ev_update");
    a.mr(3, 20); a.callTVector(impOff(32)); // BeginUpdate
    a.mr(3, 20); a.callTVector(impOff(33)); // EndUpdate
    a.b("render_frame");

    // Idle tick: handle live 3D mouse-drag OR Auto-Spin!
    a.label("ev_idle");
    a.cmpwi(16, 0);
    a.beq("idle_check_spin");
    a.callTVector(impOff(41)); // Button()
    a.cmpwi(3, 0);
    a.bne("drag_update");
    a.li(16, 0);
    a.b("ev_loop");

    a.label("drag_update");
    a.mr(3, 20); a.callTVector(impOff(13));
    a.addi(3, 2, kPtOff); a.callTVector(impOff(40)); // GetMouse(&pt)
    a.lha(28, kPtOff + 2, 2); // curX
    a.lha(29, kPtOff + 0, 2); // curY
    a.lwz(3, kLastDragXOff, 2);
    a.lwz(4, kLastDragYOff, 2);
    a.subf(5, 3, 28); // dx = curX - lastX
    a.subf(6, 4, 29); // dy = curY - lastY
    a.cmpwi(5, 0); a.bne("drag_apply");
    a.cmpwi(6, 0); a.beq("ev_loop");
    a.label("drag_apply");
    a.stw(28, kLastDragXOff, 2);
    a.stw(29, kLastDragYOff, 2);
    a.lfd(28, kIntBiasOff, 2);
    emitIntToDouble(1, 5, 7, 28);
    a.lfd(2, kDragScaleXOff, 2);
    a.lfd(3, kYawOff, 2);
    a.fmadd(3, 1, 2, 3);
    a.stfd(3, kYawOff, 2);
    emitIntToDouble(1, 6, 7, 28);
    a.lfd(2, kDragScaleYOff, 2);
    a.lfd(3, kPitchOff, 2);
    a.fmadd(3, 1, 2, 3);
    a.lfd(4, kPitchMinOff, 2); a.fcmpu(0, 3, 4); a.bge("p_lo"); a.fmr(3, 4); a.label("p_lo");
    a.lfd(4, kPitchMaxOff, 2); a.fcmpu(0, 3, 4); a.ble("p_hi"); a.fmr(3, 4); a.label("p_hi");
    a.stfd(3, kPitchOff, 2);
    a.b("render_frame");

    a.label("idle_check_spin");
    a.cmpwi(17, 0);
    a.beq("ev_loop");
    a.lfd(1, kYawOff, 2);
    a.lfd(2, kSpinStepOff, 2);
    a.lfd(3, kTwoPiOff, 2);
    a.fadd(1, 1, 2);
    a.fcmpu(0, 1, 3); a.blt("yaw_wrap_ok"); a.fsub(1, 1, 3); a.label("yaw_wrap_ok");
    a.stfd(1, kYawOff, 2);
    a.b("render_frame");

    // Keyboard Shortcuts
    a.label("ev_keydown");
    a.lwz(28, kEvtOff + 2, 2); a.andi_(28, 28, 0xFFu);
    a.lhz(29, kEvtOff + 14, 2);
    a.andi_(3, 29, 0x0100u);
    a.cmpwi(3, 0);
    a.beq("key_plain");
    a.mr(3, 28); a.callTVector(impOff(10)); // MenuKey
    a.cmpwi(3, 0); a.bne("dispatch_menu");
    a.label("key_plain");
    a.cmpwi(28, '1'); a.beq("act_eq0");
    a.cmpwi(28, '2'); a.beq("act_eq1");
    a.cmpwi(28, '3'); a.beq("act_eq2");
    a.cmpwi(28, '4'); a.beq("act_eq3");
    a.cmpwi(28, ' '); a.beq("act_spin");
    a.cmpwi(28, 's'); a.beq("act_spin");
    a.cmpwi(28, 'S'); a.beq("act_spin");
    a.cmpwi(28, 'r'); a.beq("act_reset");
    a.cmpwi(28, 'R'); a.beq("act_reset");
    a.cmpwi(28, 28);  a.beq("act_yaw_l");
    a.cmpwi(28, 29);  a.beq("act_yaw_r");
    a.cmpwi(28, 30);  a.beq("act_pitch_u");
    a.cmpwi(28, 31);  a.beq("act_pitch_d");
    a.cmpwi(28, 'q'); a.beq("do_exit");
    a.cmpwi(28, 'Q'); a.beq("do_exit");
    a.cmpwi(28, 27);  a.beq("do_exit");
    a.b("ev_loop");

    // Mouse Down
    a.label("ev_mousedown");
    a.lwz(3, kEvtOff + 10, 2); a.addi(4, 2, kHitWinOff);
    a.callTVector(impOff(34)); // FindWindow
    a.mr(28, 3);
    a.cmpwi(28, 1); a.beq("do_menu");
    a.cmpwi(28, 6); a.beq("do_goaway");
    a.cmpwi(28, 4); a.beq("do_drag");
    a.cmpwi(28, 7); a.beq("do_zoom");
    a.cmpwi(28, 8); a.beq("do_zoom");
    a.cmpwi(28, 3); a.bne("ev_loop");

    a.mr(3, 20); a.callTVector(impOff(13));
    a.lwz(3, kEvtOff + 10, 2); a.stw(3, kPtOff, 2);
    a.addi(3, 2, kPtOff); a.callTVector(impOff(35)); // GlobalToLocal
    a.lha(30, kPtOff + 0, 2); // localY
    a.lha(29, kPtOff + 2, 2); // localX

    a.cmpwi(30, kToolbarH);
    a.bge("click_vp");
    a.cmpwi(29,  84); a.blt("act_eq0");
    a.cmpwi(29, 162); a.blt("act_eq1");
    a.cmpwi(29, 242); a.blt("act_eq2");
    a.cmpwi(29, 328); a.blt("act_eq3");
    a.cmpwi(29, 400); a.blt("act_spin");
    a.cmpwi(29, 466); a.blt("act_reset");
    a.b("ev_loop");

    // Start interactive 3D drag inside viewport
    a.label("click_vp");
    a.li(16, 1);
    a.stw(29, kLastDragXOff, 2);
    a.stw(30, kLastDragYOff, 2);
    a.b("ev_loop");

    // Menu Dispatch
    a.label("do_menu");
    a.lwz(3, kEvtOff + 10, 2); a.callTVector(impOff(9)); // MenuSelect
    a.label("dispatch_menu");
    a.mr(28, 3);
    a.li(3, 0); a.callTVector(impOff(11)); // HiliteMenu(0)
    a.cmpwi(28, 0); a.beq("ev_loop");
    a.srwi16(29, 28); a.andi_(30, 28, 0xFFFFu);
    a.cmpwi(29, 129); a.beq("mf_dis");
    a.cmpwi(29, 130); a.beq("me_dis");
    a.cmpwi(29, 131); a.beq("mv_dis");
    a.b("ev_loop");

    a.label("mf_dis");
    a.cmpwi(30, 1); a.beq("act_reset");
    a.cmpwi(30, 3); a.beq("do_exit");
    a.b("ev_loop");

    a.label("me_dis");
    a.cmpwi(30, 1); a.beq("act_eq0");
    a.cmpwi(30, 2); a.beq("act_eq1");
    a.cmpwi(30, 3); a.beq("act_eq2");
    a.cmpwi(30, 4); a.beq("act_eq3");
    a.b("ev_loop");

    a.label("mv_dis");
    a.cmpwi(30, 1); a.beq("act_spin");
    a.cmpwi(30, 2); a.beq("act_reset");
    a.b("ev_loop");

    // Actions
    a.label("act_eq0"); a.li(18, 0); a.b("render_frame");
    a.label("act_eq1"); a.li(18, 1); a.b("render_frame");
    a.label("act_eq2"); a.li(18, 2); a.b("render_frame");
    a.label("act_eq3"); a.li(18, 3); a.b("render_frame");
    a.label("act_spin");
    a.cmpwi(17, 0); a.beq("spin_set1"); a.li(17, 0); a.b("render_frame");
    a.label("spin_set1"); a.li(17, 1); a.b("render_frame");
    a.label("act_reset");
    a.lfd(1, kInitYawOff, 2);   a.stfd(1, kYawOff, 2);
    a.lfd(1, kInitPitchOff, 2); a.stfd(1, kPitchOff, 2);
    a.b("render_frame");

    a.label("act_yaw_l");
    a.lfd(1, kYawOff, 2); a.lfd(2, kNudgeYawOff, 2); a.fsub(1, 1, 2); a.stfd(1, kYawOff, 2); a.b("render_frame");
    a.label("act_yaw_r");
    a.lfd(1, kYawOff, 2); a.lfd(2, kNudgeYawOff, 2); a.fadd(1, 1, 2); a.stfd(1, kYawOff, 2); a.b("render_frame");
    a.label("act_pitch_u");
    a.lfd(1, kPitchOff, 2); a.lfd(2, kNudgePitchOff, 2); a.fadd(1, 1, 2);
    a.lfd(3, kPitchMaxOff, 2); a.fcmpu(0, 1, 3); a.ble("pu_ok"); a.fmr(1, 3); a.label("pu_ok");
    a.stfd(1, kPitchOff, 2); a.b("render_frame");
    a.label("act_pitch_d");
    a.lfd(1, kPitchOff, 2); a.lfd(2, kNudgePitchOff, 2); a.fsub(1, 1, 2);
    a.lfd(3, kPitchMinOff, 2); a.fcmpu(0, 1, 3); a.bge("pd_ok"); a.fmr(1, 3); a.label("pd_ok");
    a.stfd(1, kPitchOff, 2); a.b("render_frame");

    a.label("do_drag");
    a.lwz(3, kHitWinOff, 2); a.lwz(4, kEvtOff + 10, 2); a.addi(5, 23, 86);
    a.callTVector(impOff(36)); a.b("render_frame");

    a.label("do_zoom");
    a.lwz(3, kHitWinOff, 2); a.lwz(4, kEvtOff + 10, 2); a.mr(5, 28);
    a.callTVector(impOff(38)); a.cmpwi(3, 0); a.beq("ev_loop");
    a.lwz(3, kHitWinOff, 2); a.mr(4, 28); a.li(5, 1); a.callTVector(impOff(39));
    a.lha(3, 18, 20); a.lha(4, 22, 20); a.subf(21, 3, 4);
    a.lha(3, 16, 20); a.lha(4, 20, 20); a.subf(22, 3, 4);
    a.b("render_frame");

    a.label("do_goaway");
    a.lwz(3, kHitWinOff, 2); a.lwz(4, kEvtOff + 10, 2);
    a.callTVector(impOff(37)); a.cmpwi(3, 0); a.bne("do_exit"); a.b("ev_loop");

    a.label("do_exit");
    a.callTVector(impOff(42));
    a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("Graphing Calculator (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// =========================================================================
// Built-in Native PowerPC G3 32-bit Direct Color Raytracer (PPC)!
// Genuine 32-bit Big-Endian PowerPC IEEE-754 FPU code (fmadd / fmsub / fnmsub / fsel /
// fsqrt / fdiv / fctiwz) traces reflective chrome & colored spheres with Phong specular
// highlights, hard cast shadows, 1-bounce reflections, an infinite perspective
// checkerboard floor with distance fog and a gradient sky + sun glow, directly into a
// 32-bit xRGB8888 offscreen GWorld PixMap, then blits to screen via CopyBits with
// QuickDraw ditherCopy (4x4 Bayer ordered dither + bilinear scaling) toggle!
// =========================================================================
bool buildRaytracerPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    const std::vector<std::pair<const char*, uint8_t>> imps = {
        {"InitGraf",        kPEFTVectorSymbol}, // 0
        {"InitFonts",       kPEFTVectorSymbol}, // 1
        {"InitWindows",     kPEFTVectorSymbol}, // 2
        {"InitMenus",       kPEFTVectorSymbol}, // 3
        {"InitCursor",      kPEFTVectorSymbol}, // 4
        {"NewMenu",         kPEFTVectorSymbol}, // 5
        {"AppendMenu",      kPEFTVectorSymbol}, // 6
        {"InsertMenu",      kPEFTVectorSymbol}, // 7
        {"DrawMenuBar",     kPEFTVectorSymbol}, // 8
        {"MenuSelect",      kPEFTVectorSymbol}, // 9
        {"MenuKey",         kPEFTVectorSymbol}, // 10
        {"HiliteMenu",      kPEFTVectorSymbol}, // 11
        {"NewCWindow",      kPEFTVectorSymbol}, // 12
        {"SetPort",         kPEFTVectorSymbol}, // 13
        {"SetRect",         kPEFTVectorSymbol}, // 14
        {"EraseRect",       kPEFTVectorSymbol}, // 15
        {"PaintRect",       kPEFTVectorSymbol}, // 16
        {"FrameRoundRect",  kPEFTVectorSymbol}, // 17
        {"PaintRoundRect",  kPEFTVectorSymbol}, // 18
        {"MoveTo",          kPEFTVectorSymbol}, // 19
        {"LineTo",          kPEFTVectorSymbol}, // 20
        {"RGBForeColor",    kPEFTVectorSymbol}, // 21
        {"TextFont",        kPEFTVectorSymbol}, // 22
        {"TextSize",        kPEFTVectorSymbol}, // 23
        {"DrawString",      kPEFTVectorSymbol}, // 24
        {"WaitNextEvent",   kPEFTVectorSymbol}, // 25
        {"BeginUpdate",     kPEFTVectorSymbol}, // 26
        {"EndUpdate",       kPEFTVectorSymbol}, // 27
        {"FindWindow",      kPEFTVectorSymbol}, // 28
        {"GlobalToLocal",   kPEFTVectorSymbol}, // 29
        {"DragWindow",      kPEFTVectorSymbol}, // 30
        {"TrackGoAway",     kPEFTVectorSymbol}, // 31
        {"TrackBox",        kPEFTVectorSymbol}, // 32
        {"ZoomWindow",      kPEFTVectorSymbol}, // 33
        {"GetMouse",        kPEFTVectorSymbol}, // 34
        {"Button",          kPEFTVectorSymbol}, // 35
        {"ExitToShell",     kPEFTVectorSymbol}, // 36
        {"NewGWorld",       kPEFTVectorSymbol}, // 37
        {"GetGWorldPixMap", kPEFTVectorSymbol}, // 38
        {"GetPixBaseAddr",  kPEFTVectorSymbol}, // 39
        {"CopyBits",        kPEFTVectorSymbol}, // 40
        {"Microseconds",    kPEFTVectorSymbol}, // 41
        {"sprintf",         kPEFTVectorSymbol}, // 42
        {"strlen",          kPEFTVectorSymbol}, // 43
        {"sin",             kPEFTVectorSymbol}, // 44
        {"cos",             kPEFTVectorSymbol}, // 45
        {"qd",              kPEFDataSymbol},    // 46
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    // Internal 32-bit render target (scaled crisply into the window viewport by CopyBits)
    constexpr int16_t kRtW       = kRaytracerPPCRenderW; // 320
    constexpr int16_t kRtH       = kRaytracerPPCRenderH; // 200
    constexpr int16_t kToolbarH  = 30;
    constexpr int16_t kStatusH   = 20;
    constexpr int16_t kNumSph    = 5;
    constexpr int16_t kSphStride = 72;  // cx, cy, cz, r^2, 1/r, colR, colG, colB, refl
    constexpr int16_t kPresetStr = 128; // 16 doubles per lighting preset

    // ---- RTOC Data Layout (imports occupy 8..195) ----
    constexpr int16_t kZero       = 200;
    constexpr int16_t kOne        = 208;
    constexpr int16_t kHalf       = 216;
    constexpr int16_t kEps        = 224;
    constexpr int16_t kNegTiny    = 232;
    constexpr int16_t kBig        = 240;
    constexpr int16_t k255        = 248;
    constexpr int16_t kCheckBias  = 256;
    constexpr int16_t kFogK       = 264;
    constexpr int16_t kAngle      = 272;
    constexpr int16_t kInitAngle  = 280;
    constexpr int16_t kAngleStep  = 288;
    constexpr int16_t kTwoPi      = 296;
    constexpr int16_t kCosPitch   = 304;
    constexpr int16_t kSinPitch   = 312;
    constexpr int16_t kCamDist    = 320;
    constexpr int16_t kTargetY    = 328;
    constexpr int16_t kPixScale   = 336;
    constexpr int16_t kHalfW      = 344;
    constexpr int16_t kHalfH      = 352;
    constexpr int16_t kFloorRefl  = 360;
    constexpr int16_t kIntTmp     = 368;
    constexpr int16_t kDragScale  = 376;
    constexpr int16_t kIntBias    = 384;
    constexpr int16_t kIntCvt     = 392;
    constexpr int16_t kSinA       = 408;
    constexpr int16_t kEye        = 416; // 3 doubles
    constexpr int16_t kStepR      = 440; // 3 doubles
    constexpr int16_t kStepU      = 464; // 3 doubles
    constexpr int16_t kRow0       = 488; // 3 doubles
    constexpr int16_t kActL       = 512; // Active lighting block (15 doubles, mirrors preset layout)
    constexpr int16_t kActLC      = 536;
    constexpr int16_t kAmb        = 560;
    constexpr int16_t kSpecK      = 568;
    constexpr int16_t kHor        = 576;
    constexpr int16_t kSkyD       = 600;
    constexpr int16_t kSunK       = 624;
    constexpr int16_t kRayO       = 632;
    constexpr int16_t kRayD       = 656;
    constexpr int16_t kHitN       = 680;
    constexpr int16_t kHitR       = 704;
    constexpr int16_t kBase       = 728;
    constexpr int16_t kRefl       = 752;
    constexpr int16_t kHitT       = 760;
    constexpr int16_t kNdotL      = 768;
    constexpr int16_t kCosA       = 776;
    constexpr int16_t kEvt        = 784; // 16B EventRecord
    constexpr int16_t kRect       = 800;
    constexpr int16_t kSrcRect    = 808;
    constexpr int16_t kPt         = 816;
    constexpr int16_t kHitWin     = 820;
    constexpr int16_t kGwOut      = 824;
    constexpr int16_t kLastDragX  = 828;
    constexpr int16_t kT0         = 832;
    constexpr int16_t kT1         = 840;
    constexpr int16_t kRaysOff    = 852;
    constexpr int16_t kColToolbar = 856;
    constexpr int16_t kColBtnFill = 864;
    constexpr int16_t kColBtnAct  = 872;
    constexpr int16_t kColBlack   = 880;
    constexpr int16_t kColWhite   = 888;
    constexpr int16_t kColHair    = 896;
    constexpr int16_t kHudBuf     = 912; // 160B Pascal string
    constexpr int16_t kSphOff     = 1072; // 5 spheres x 72B = 360B -> 1072..1431
    constexpr int16_t kPresetOff  = 1440; // 3 presets x 128B = 384B -> 1440..1823
    constexpr int16_t kTileA      = 1824;
    constexpr int16_t kTileB      = 1848;
    constexpr int16_t kMsOff      = 1872;
    constexpr int16_t kFpsOff     = 1876;
    constexpr int16_t kMinW       = 1880;
    constexpr int16_t kRotStep    = 1888;
    constexpr int16_t kSkyMax     = 1896; // clamp for sky gradient parameter (reflections look straight up!)
    static_assert(kSphOff + kNumSph * kSphStride <= kPresetOff, "sphere table overlaps presets");
    static_assert(kPresetOff + 3 * kPresetStr <= kTileA, "presets overlap tiles");

    std::vector<uint8_t> data(1904, 0);
    auto putDouble = [&](int16_t off, double v) {
        uint64_t b = 0; std::memcpy(&b, &v, 8);
        for (int i = 0; i < 8; ++i) {
            data[static_cast<size_t>(off + i)] = static_cast<uint8_t>((b >> (56 - i * 8)) & 0xFFu);
        }
    };
    auto putU32 = [&](int16_t off, uint32_t v) {
        for (int i = 0; i < 4; ++i) {
            data[static_cast<size_t>(off + i)] = static_cast<uint8_t>((v >> (24 - i * 8)) & 0xFFu);
        }
    };
    auto putRGB = [&](int16_t off, uint8_t r, uint8_t g, uint8_t b) {
        data[static_cast<size_t>(off + 0)] = r; data[static_cast<size_t>(off + 1)] = r;
        data[static_cast<size_t>(off + 2)] = g; data[static_cast<size_t>(off + 3)] = g;
        data[static_cast<size_t>(off + 4)] = b; data[static_cast<size_t>(off + 5)] = b;
    };

    const double kPitch = 0.21;
    putDouble(kZero,      0.0);
    putDouble(kOne,       1.0);
    putDouble(kHalf,      0.5);
    putDouble(kEps,       1.0e-3);
    putDouble(kNegTiny,  -1.0e-6);
    putDouble(kBig,       1.0e30);
    putDouble(k255,       255.0);
    putDouble(kCheckBias, 4096.0);
    putDouble(kFogK,      26.0);
    putDouble(kAngle,     0.55);
    putDouble(kInitAngle, 0.55);
    putDouble(kAngleStep, 0.06);
    putDouble(kTwoPi,     6.283185307179586);
    putDouble(kCosPitch,  std::cos(kPitch));
    putDouble(kSinPitch,  std::sin(kPitch));
    putDouble(kCamDist,   7.4);
    putDouble(kTargetY,   0.85);
    putDouble(kPixScale,  2.0 * 0.56 / static_cast<double>(kRtW));
    putDouble(kHalfW,     static_cast<double>(kRtW) * 0.5 - 0.5);
    putDouble(kHalfH,     static_cast<double>(kRtH) * 0.5 - 0.5);
    putDouble(kFloorRefl, 0.18);
    putDouble(kDragScale, 0.012);
    putU32(kIntBias + 0, 0x43300000u);
    putU32(kIntBias + 4, 0x80000000u);
    putU32(kIntCvt + 0,  0x43300000u);
    putDouble(kMinW,      0.02);
    putDouble(kRotStep,   0.15);
    putDouble(kSkyMax,    1.0 / 3.2);

    putRGB(kColToolbar, 232, 232, 238);
    putRGB(kColBtnFill, 250, 250, 252);
    putRGB(kColBtnAct,   36,  98, 206);
    putRGB(kColBlack,     0,   0,   0);
    putRGB(kColWhite,   255, 255, 255);
    putRGB(kColHair,    120, 124, 134);

    // Scene: 5 spheres {center, radius, color, reflectivity}
    struct Sph { double x, y, z, r, cr, cg, cb, refl; };
    const Sph spheres[kNumSph] = {
        { 0.00, 1.00,  0.00, 1.00, 0.92, 0.93, 0.97, 0.78}, // Polished chrome centerpiece
        {-2.15, 0.65,  0.85, 0.65, 0.95, 0.17, 0.15, 0.16}, // Glossy Apple red
        { 1.95, 0.72,  1.05, 0.72, 0.16, 0.42, 0.98, 0.20}, // Cobalt blue
        { 0.70, 0.46, -1.95, 0.46, 1.00, 0.76, 0.16, 0.34}, // Gold
        {-1.05, 0.36, -1.70, 0.36, 0.22, 0.86, 0.34, 0.14}, // Emerald green
    };
    for (int i = 0; i < kNumSph; ++i) {
        int16_t b = static_cast<int16_t>(kSphOff + i * kSphStride);
        putDouble(static_cast<int16_t>(b +  0), spheres[i].x);
        putDouble(static_cast<int16_t>(b +  8), spheres[i].y);
        putDouble(static_cast<int16_t>(b + 16), spheres[i].z);
        putDouble(static_cast<int16_t>(b + 24), spheres[i].r * spheres[i].r);
        putDouble(static_cast<int16_t>(b + 32), 1.0 / spheres[i].r);
        putDouble(static_cast<int16_t>(b + 40), spheres[i].cr);
        putDouble(static_cast<int16_t>(b + 48), spheres[i].cg);
        putDouble(static_cast<int16_t>(b + 56), spheres[i].cb);
        putDouble(static_cast<int16_t>(b + 64), spheres[i].refl);
    }

    // Lighting presets: L(3, normalized), lightColor(3), ambient, specK, horizon(3), skyDelta(3), sunK
    struct Preset { double lx, ly, lz, lr, lg, lb, amb, spec, hr, hg, hb, zr, zg, zb, sun; };
    const Preset presets[3] = {
        {-0.70, 0.62,  0.30, 1.00, 0.97, 0.90, 0.22, 0.90, 0.80, 0.88, 1.00, 0.20, 0.42, 0.86, 0.55}, // Sun
        { 0.82, 0.30,  0.52, 1.00, 0.62, 0.34, 0.15, 0.80, 1.00, 0.60, 0.36, 0.16, 0.13, 0.40, 0.95}, // Sunset
        { 0.22, 1.00, -0.32, 1.00, 1.00, 1.00, 0.30, 1.00, 0.64, 0.66, 0.70, 0.15, 0.16, 0.20, 0.15}, // Studio
    };
    for (int p = 0; p < 3; ++p) {
        const Preset& s = presets[p];
        double len = std::sqrt(s.lx * s.lx + s.ly * s.ly + s.lz * s.lz);
        int16_t b = static_cast<int16_t>(kPresetOff + p * kPresetStr);
        const double vals[15] = {
            s.lx / len, s.ly / len, s.lz / len, s.lr, s.lg, s.lb, s.amb, s.spec,
            s.hr, s.hg, s.hb,
            (s.zr - s.hr) * 3.2, (s.zg - s.hg) * 3.2, (s.zb - s.hb) * 3.2, // sky gradient (scaled by view pitch)
            s.sun
        };
        for (int i = 0; i < 15; ++i) putDouble(static_cast<int16_t>(b + i * 8), vals[i]);
    }
    putDouble(kTileA + 0,  0.93); putDouble(kTileA + 8,  0.93); putDouble(kTileA + 16, 0.89);
    putDouble(kTileB + 0,  0.12); putDouble(kTileB + 8,  0.14); putDouble(kTileB + 16, 0.21);

    auto addPStr = [&](const std::string& s) -> int16_t {
        int16_t off = static_cast<int16_t>(data.size());
        size_t n = std::min<size_t>(s.size(), 255);
        data.push_back(static_cast<uint8_t>(n));
        data.insert(data.end(), s.begin(), s.begin() + static_cast<ptrdiff_t>(n));
        data.push_back(0);
        while (data.size() & 3u) data.push_back(0);
        return off;
    };
    auto addCStr = [&](const std::string& s) -> int16_t {
        int16_t off = static_cast<int16_t>(data.size());
        data.insert(data.end(), s.begin(), s.end());
        data.push_back(0);
        while (data.size() & 3u) data.push_back(0);
        return off;
    };

    int16_t sTitle     = addPStr("Raytracer (PowerPC G3 FPU - 32-bit Direct Color)");
    int16_t sMApple    = addPStr("\x14");
    int16_t sMAppleIt  = addPStr("About Raytracer (PPC)...");
    int16_t sMFile     = addPStr("File");
    int16_t sMFileIt   = addPStr("Reset View/R;-;Quit/Q");
    int16_t sMView     = addPStr("View");
    int16_t sMViewIt   = addPStr("Toggle Orbit/O;Cycle Lighting/L;Toggle Dither/D");
    int16_t sBOrbit    = addPStr("Orbit");
    int16_t sBLight0   = addPStr("Light: Sun");
    int16_t sBLight1   = addPStr("Light: Sunset");
    int16_t sBLight2   = addPStr("Light: Studio");
    int16_t sBDithOn   = addPStr("Dither: On");
    int16_t sBDithOff  = addPStr("Dither: Off");
    int16_t sBReset    = addPStr("Reset");
    int16_t cLight0    = addCStr("Sun");
    int16_t cLight1    = addCStr("Sunset");
    int16_t cLight2    = addCStr("Studio");
    int16_t cOn        = addCStr("On");
    int16_t cOff       = addCStr("Off");
    int16_t cHudFmt    = addCStr("%s light | Dither:%s | %dms (%d FPS) | %d rays/frame | Drag to orbit");

    // Register map (non-volatile, persistent across Toolbox calls):
    //   r16 = orbitOn, r17 = lightMode (0..2), r18 = ditherOn, r28 = dragging
    //   r20 = winPtr, r21 = winW, r22 = winH, r23 = qdBase, r24 = gwPtr, r25 = gwPixMapH, r26 = pixBase
    // Render loop scratch (no Toolbox calls inside!):
    //   r14 = bounce, r15 = hitId, r19 = rays, r29 = rows, r30 = dstPtr, r31 = cols
    //   f14..f16 = row dir, f17..f19 = column step, f20..f22 = pixel dir, f23..f25 = color acc, f26 = weight
    //   f27..f29 = hit point P
    PPCAsm a;
    a.mflr(0);
    a.stw(0, 8, 1);
    a.stwu(1, -128, 1);

    a.lwz(23, impOff(46), 2); // qdBase
    a.addi(3, 23, 202);
    a.callTVector(impOff(0)); // InitGraf
    a.callTVector(impOff(1)); // InitFonts
    a.callTVector(impOff(2)); // InitWindows
    a.callTVector(impOff(3)); // InitMenus
    a.callTVector(impOff(4)); // InitCursor

    auto addMenu = [&](int16_t id, int16_t titleOff, int16_t itemsOff) {
        a.li(3, id); a.addi(4, 2, titleOff); a.callTVector(impOff(5));
        a.mr(29, 3);
        a.addi(4, 2, itemsOff); a.callTVector(impOff(6));
        a.mr(3, 29); a.li(4, 0); a.callTVector(impOff(7));
    };
    addMenu(128, sMApple, sMAppleIt);
    addMenu(129, sMFile,  sMFileIt);
    addMenu(130, sMView,  sMViewIt);
    a.callTVector(impOff(8)); // DrawMenuBar

    // 32-bit xRGB8888 offscreen GWorld (320 x 200)
    a.addi(3, 2, kSrcRect); a.li(4, 0); a.li(5, 0); a.li(6, kRtW); a.li(7, kRtH);
    a.callTVector(impOff(14)); // SetRect
    a.addi(3, 2, kGwOut); a.li(4, 32); a.addi(5, 2, kSrcRect); a.li(6, 0); a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(37)); // NewGWorld(&gw, 32, &bounds, nil, nil, 0)
    a.lwz(24, kGwOut, 2);
    a.mr(3, 24); a.callTVector(impOff(38)); a.mr(25, 3); // GetGWorldPixMap
    a.mr(3, 25); a.callTVector(impOff(39)); a.mr(26, 3); // GetPixBaseAddr

    // Window geometry: 640 x (30 + 400 + 20) on large screens, adaptive on 640x480
    a.lha(29, 92, 23); // screenW
    a.lha(30, 90, 23); // screenH
    a.addi(21, 29, -40);
    a.addi(22, 30, -64);
    a.cmpwi(21, 2 * kRtW); a.ble("rt_w_ok"); a.li(21, 2 * kRtW); a.label("rt_w_ok");
    a.cmpwi(22, static_cast<int16_t>(kToolbarH + 2 * kRtH + kStatusH)); a.ble("rt_h_ok");
    a.li(22, static_cast<int16_t>(kToolbarH + 2 * kRtH + kStatusH)); a.label("rt_h_ok");
    a.subf(3, 21, 29); a.srwi(3, 3, 1);
    a.mr(4, 3); a.li(5, 44); a.add(6, 3, 21); a.addi(7, 22, 44);
    a.addi(3, 2, kRect);
    a.callTVector(impOff(14)); // SetRect
    a.li(3, 0); a.addi(4, 2, kRect); a.addi(5, 2, sTitle);
    a.li(6, 1); a.li(7, 8); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(12)); // NewCWindow
    a.mr(20, 3);
    a.callTVector(impOff(13)); // SetPort

    a.li(16, 1);  // orbitOn
    a.li(17, 0);  // lightMode = Sun
    a.li(18, 1);  // ditherOn
    a.li(28, 0);  // dragging

    // =========================================================================
    // RENDER FRAME (camera setup + per-pixel raytrace)
    // =========================================================================
    a.label("render_frame");
    a.addi(3, 2, kT0); a.callTVector(impOff(41)); // Microseconds(&t0)

    // Copy active lighting preset (15 doubles) -> kActL..kSunK
    a.mulli(4, 17, kPresetStr);
    a.addi(3, 2, kPresetOff);
    a.add(3, 3, 4);
    a.addi(4, 2, kActL);
    a.li(5, 15); a.mtctr(5);
    a.label("rt_preset_copy");
    a.lfd(0, 0, 3); a.stfd(0, 0, 4);
    a.addi(3, 3, 8); a.addi(4, 4, 8);
    a.bdnz("rt_preset_copy");

    // sin / cos of orbit angle via MathLib
    a.lfd(1, kAngle, 2); a.callTVector(impOff(45)); a.stfd(1, kCosA, 2);
    a.lfd(1, kAngle, 2); a.callTVector(impOff(44)); a.stfd(1, kSinA, 2);

    // Camera basis: F = (-s*cp, -sp, c*cp), R = (c, 0, s), U = (-s*sp, cp, c*sp)
    a.lfd(20, kCosA, 2); a.lfd(21, kSinA, 2);
    a.lfd(22, kCosPitch, 2); a.lfd(23, kSinPitch, 2);
    a.lfd(24, kCamDist, 2); a.lfd(25, kPixScale, 2); a.lfd(26, kTargetY, 2);
    a.fmul(1, 21, 22); a.fneg(1, 1);   // Fx
    a.fneg(2, 23);                     // Fy
    a.fmul(3, 20, 22);                 // Fz
    a.fmul(7, 21, 23); a.fneg(7, 7);   // Ux
    a.fmr(8, 22);                      // Uy
    a.fmul(9, 20, 23);                 // Uz
    // Eye = (0, ty, 0) - dist * F
    a.fmul(10, 24, 1); a.fneg(10, 10); a.stfd(10, kEye + 0, 2);
    a.fnmsub(10, 24, 2, 26);           a.stfd(10, kEye + 8, 2);
    a.fmul(10, 24, 3); a.fneg(10, 10); a.stfd(10, kEye + 16, 2);
    // StepR = R * s, StepU = U * s
    a.fmul(10, 20, 25); a.stfd(10, kStepR + 0, 2);
    a.lfd(10, kZero, 2); a.stfd(10, kStepR + 8, 2);
    a.fmul(10, 21, 25); a.stfd(10, kStepR + 16, 2);
    a.fmul(10, 7, 25);  a.stfd(10, kStepU + 0, 2);
    a.fmul(10, 8, 25);  a.stfd(10, kStepU + 8, 2);
    a.fmul(10, 9, 25);  a.stfd(10, kStepU + 16, 2);
    // Row0 = F - StepR * halfW + StepU * halfH
    a.lfd(27, kHalfW, 2); a.lfd(28, kHalfH, 2);
    for (int c = 0; c < 3; ++c) {
        a.lfd(10, static_cast<int16_t>(kStepR + c * 8), 2);
        a.lfd(11, static_cast<int16_t>(kStepU + c * 8), 2);
        a.fnmsub(12, 10, 27, static_cast<uint32_t>(1 + c));
        a.fmadd(12, 11, 28, 12);
        a.stfd(12, static_cast<int16_t>(kRow0 + c * 8), 2);
    }

    // Per-pixel raytrace loop
    a.li(19, 0);
    a.lfd(14, kRow0 + 0, 2);  a.lfd(15, kRow0 + 8, 2);  a.lfd(16, kRow0 + 16, 2);
    a.lfd(17, kStepR + 0, 2); a.lfd(18, kStepR + 8, 2); a.lfd(19, kStepR + 16, 2);
    a.mr(30, 26);
    a.li(29, kRtH);

    a.label("rt_row_loop");
    a.fmr(20, 14); a.fmr(21, 15); a.fmr(22, 16);
    a.li(31, kRtW);

    a.label("rt_pix_loop");
    // D = normalize(pixelDir) using genuine PPC fsqrt + fdiv!
    a.fmul(0, 20, 20); a.fmadd(0, 21, 21, 0); a.fmadd(0, 22, 22, 0);
    a.fsqrt(0, 0);
    a.lfd(8, kOne, 2); a.fdiv(0, 8, 0);
    a.fmul(4, 20, 0); a.fmul(5, 21, 0); a.fmul(6, 22, 0);
    a.stfd(4, kRayD + 0, 2); a.stfd(5, kRayD + 8, 2); a.stfd(6, kRayD + 16, 2);
    a.lfd(1, kEye + 0, 2); a.lfd(2, kEye + 8, 2); a.lfd(3, kEye + 16, 2);
    a.stfd(1, kRayO + 0, 2); a.stfd(2, kRayO + 8, 2); a.stfd(3, kRayO + 16, 2);
    a.lfd(23, kZero, 2); a.fmr(24, 23); a.fmr(25, 23);
    a.lfd(26, kOne, 2);
    a.li(14, 0);

    a.label("rt_bounce");
    a.lfd(1, kRayO + 0, 2); a.lfd(2, kRayO + 8, 2); a.lfd(3, kRayO + 16, 2);
    a.lfd(4, kRayD + 0, 2); a.lfd(5, kRayD + 8, 2); a.lfd(6, kRayD + 16, 2);
    a.bl("rt_isect");
    a.cmpwi(3, 0);
    a.blt("rt_miss");
    a.mr(15, 3);
    a.stfd(7, kHitT, 2);
    a.fmadd(27, 7, 4, 1); a.fmadd(28, 7, 5, 2); a.fmadd(29, 7, 6, 3); // P = O + t*D
    a.cmpwi(15, 0);
    a.bne("rt_hit_sphere");

    // Checkerboard floor (plane y = 0)
    a.lfd(0, kZero, 2); a.stfd(0, kHitN + 0, 2); a.stfd(0, kHitN + 16, 2);
    a.lfd(0, kOne, 2);  a.stfd(0, kHitN + 8, 2);
    a.lfd(8, kCheckBias, 2);
    a.fadd(9, 27, 8); a.fctiwz(9, 9); a.stfd(9, kIntTmp, 2); a.lwz(5, kIntTmp + 4, 2);
    a.fadd(9, 29, 8); a.fctiwz(9, 9); a.stfd(9, kIntTmp, 2); a.lwz(6, kIntTmp + 4, 2);
    a.add(5, 5, 6);
    a.andi_(5, 5, 1u);
    a.addi(6, 2, kTileA);
    a.beq("rt_tile_sel");
    a.addi(6, 2, kTileB);
    a.label("rt_tile_sel");
    a.lfd(0, 0, 6);  a.stfd(0, kBase + 0, 2);
    a.lfd(0, 8, 6);  a.stfd(0, kBase + 8, 2);
    a.lfd(0, 16, 6); a.stfd(0, kBase + 16, 2);
    a.lfd(0, kFloorRefl, 2); a.stfd(0, kRefl, 2);
    a.b("rt_shade");

    a.label("rt_hit_sphere"); // r4 = sphere record
    a.lfd(0, 32, 4); // 1/r
    a.lfd(8, 0, 4);  a.fsub(8, 27, 8); a.fmul(8, 8, 0); a.stfd(8, kHitN + 0, 2);
    a.lfd(8, 8, 4);  a.fsub(8, 28, 8); a.fmul(8, 8, 0); a.stfd(8, kHitN + 8, 2);
    a.lfd(8, 16, 4); a.fsub(8, 29, 8); a.fmul(8, 8, 0); a.stfd(8, kHitN + 16, 2);
    a.lfd(0, 40, 4); a.stfd(0, kBase + 0, 2);
    a.lfd(0, 48, 4); a.stfd(0, kBase + 8, 2);
    a.lfd(0, 56, 4); a.stfd(0, kBase + 16, 2);
    a.lfd(0, 64, 4); a.stfd(0, kRefl, 2);

    a.label("rt_shade");
    a.lfd(8, kHitN + 0, 2); a.lfd(9, kHitN + 8, 2); a.lfd(10, kHitN + 16, 2);
    // R = D - 2(D.N)N via genuine PPC fnmsub!
    a.fmul(11, 4, 8); a.fmadd(11, 5, 9, 11); a.fmadd(11, 6, 10, 11);
    a.fadd(11, 11, 11);
    a.fnmsub(0, 11, 8, 4);  a.stfd(0, kHitR + 0, 2);
    a.fnmsub(0, 11, 9, 5);  a.stfd(0, kHitR + 8, 2);
    a.fnmsub(0, 11, 10, 6); a.stfd(0, kHitR + 16, 2);
    // N.L
    a.lfd(4, kActL + 0, 2); a.lfd(5, kActL + 8, 2); a.lfd(6, kActL + 16, 2);
    a.fmul(12, 8, 4); a.fmadd(12, 9, 5, 12); a.fmadd(12, 10, 6, 12);
    a.lfd(0, kZero, 2);
    a.fcmpu(0, 12, 0);
    a.ble("rt_unlit");
    a.stfd(12, kNdotL, 2);
    // Hard shadow ray toward the light from P + N*eps
    a.lfd(0, kEps, 2);
    a.fmadd(1, 8, 0, 27); a.fmadd(2, 9, 0, 28); a.fmadd(3, 10, 0, 29);
    a.bl("rt_isect");
    a.cmpwi(3, 0);
    a.bge("rt_unlit");
    // Phong specular: max(R.L, 0)^32 * specK
    a.lfd(8, kHitR + 0, 2); a.lfd(9, kHitR + 8, 2); a.lfd(10, kHitR + 16, 2);
    a.fmul(11, 8, 4); a.fmadd(11, 9, 5, 11); a.fmadd(11, 10, 6, 11);
    a.lfd(0, kZero, 2);
    a.fsel(11, 11, 11, 0);
    for (int i = 0; i < 5; ++i) a.fmul(11, 11, 11);
    a.lfd(0, kSpecK, 2); a.fmul(13, 11, 0);
    a.lfd(12, kNdotL, 2);
    a.b("rt_combine");
    a.label("rt_unlit");
    a.lfd(12, kZero, 2);
    a.lfd(13, kZero, 2);

    a.label("rt_combine"); // local color -> f1, f2, f3
    a.lfd(8, kAmb, 2);
    for (int c = 0; c < 3; ++c) {
        a.lfd(0, static_cast<int16_t>(kActLC + c * 8), 2);
        a.fmadd(9, 12, 0, 8);                                  // ambient + N.L * lightColor
        a.lfd(10, static_cast<int16_t>(kBase + c * 8), 2);
        a.fmul(10, 10, 9);
        a.fmadd(static_cast<uint32_t>(1 + c), 13, 0, 10);      // + specular * lightColor
    }
    // Distance fog on the infinite floor
    a.cmpwi(15, 0);
    a.bne("rt_no_fog");
    a.lfd(0, kHitT, 2); a.lfd(9, kFogK, 2);
    a.fadd(9, 0, 9); a.fdiv(9, 0, 9); // fog = t / (t + K)
    for (int c = 0; c < 3; ++c) {
        uint32_t fc = static_cast<uint32_t>(1 + c);
        a.lfd(10, static_cast<int16_t>(kHor + c * 8), 2);
        a.fsub(10, 10, fc);
        a.fmadd(fc, 10, 9, fc);
    }
    a.label("rt_no_fog");
    // Accumulate: acc += w*(1-k)*local; w *= k (last bounce uses k = 0)
    a.lfd(9, kRefl, 2);
    a.cmpwi(14, 0);
    a.beq("rt_k_ok");
    a.lfd(9, kZero, 2);
    a.label("rt_k_ok");
    a.lfd(0, kOne, 2);
    a.fsub(10, 0, 9); a.fmul(10, 10, 26);
    a.fmadd(23, 10, 1, 23); a.fmadd(24, 10, 2, 24); a.fmadd(25, 10, 3, 25);
    a.fmul(26, 26, 9);
    a.lfd(0, kMinW, 2);
    a.fcmpu(0, 26, 0);
    a.blt("rt_px_done");
    // Reflection bounce: O = P + N*eps, D = R
    a.lfd(0, kEps, 2);
    a.lfd(8, kHitN + 0, 2); a.fmadd(1, 8, 0, 27); a.stfd(1, kRayO + 0, 2);
    a.lfd(8, kHitN + 8, 2); a.fmadd(2, 8, 0, 28); a.stfd(2, kRayO + 8, 2);
    a.lfd(8, kHitN + 16, 2); a.fmadd(3, 8, 0, 29); a.stfd(3, kRayO + 16, 2);
    a.lfd(0, kHitR + 0, 2);  a.stfd(0, kRayD + 0, 2);
    a.lfd(0, kHitR + 8, 2);  a.stfd(0, kRayD + 8, 2);
    a.lfd(0, kHitR + 16, 2); a.stfd(0, kRayD + 16, 2);
    a.addi(14, 14, 1);
    a.b("rt_bounce");

    // Sky gradient + sun glow (D still in f4..f6)
    a.label("rt_miss");
    a.lfd(0, kZero, 2);
    a.fsel(9, 5, 5, 0); // s = max(Dy, 0)
    a.lfd(10, kSkyMax, 2);
    a.fsub(11, 9, 10);
    a.fsel(9, 11, 10, 9); // s = min(s, skyMax) -> zenith color never overshoots
    a.lfd(10, kActL + 0, 2);  a.fmul(11, 4, 10);
    a.lfd(10, kActL + 8, 2);  a.fmadd(11, 5, 10, 11);
    a.lfd(10, kActL + 16, 2); a.fmadd(11, 6, 10, 11);
    a.fsel(11, 11, 11, 0);
    for (int i = 0; i < 6; ++i) a.fmul(11, 11, 11); // ^64
    a.lfd(0, kSunK, 2); a.fmul(11, 11, 0);
    for (int c = 0; c < 3; ++c) {
        a.lfd(10, static_cast<int16_t>(kSkyD + c * 8), 2);
        a.lfd(12, static_cast<int16_t>(kHor + c * 8), 2);
        a.fmadd(12, 9, 10, 12);
        a.lfd(10, static_cast<int16_t>(kActLC + c * 8), 2);
        a.fmadd(12, 11, 10, 12);
        uint32_t acc = static_cast<uint32_t>(23 + c);
        a.fmadd(acc, 26, 12, acc);
    }

    // Clamp via fsel, scale to 0..255 & store xRGB8888 pixel
    a.label("rt_px_done");
    a.lfd(0, kZero, 2); a.lfd(8, kOne, 2); a.lfd(9, k255, 2); a.lfd(10, kHalf, 2);
    for (int c = 0; c < 3; ++c) {
        uint32_t acc = static_cast<uint32_t>(23 + c);
        a.fsub(11, acc, 8);
        a.fsel(12, 11, 8, acc);  // min(acc, 1)
        a.fsel(12, 12, 12, 0);   // max(.., 0)
        a.fmadd(12, 12, 9, 10);  // * 255 + 0.5
        a.fctiwz(12, 12);
        a.stfd(12, kIntTmp, 2);
        a.lwz(5, kIntTmp + 4, 2);
        a.stb(5, static_cast<int16_t>(1 + c), 30);
    }
    a.addi(30, 30, 4);
    a.fadd(20, 20, 17); a.fadd(21, 21, 18); a.fadd(22, 22, 19);
    a.addi(31, 31, -1);
    a.cmpwi(31, 0);
    a.bne("rt_pix_loop");
    a.lfd(0, kStepU + 0, 2);  a.fsub(14, 14, 0);
    a.lfd(0, kStepU + 8, 2);  a.fsub(15, 15, 0);
    a.lfd(0, kStepU + 16, 2); a.fsub(16, 16, 0);
    a.addi(29, 29, -1);
    a.cmpwi(29, 0);
    a.bne("rt_row_loop");
    a.stw(19, kRaysOff, 2);

    // Frame timing -> ms / FPS
    a.addi(3, 2, kT1); a.callTVector(impOff(41));
    a.lwz(3, static_cast<int16_t>(kT0 + 4), 2);
    a.lwz(4, static_cast<int16_t>(kT1 + 4), 2);
    a.subf(5, 3, 4);
    a.li(6, 1000);
    a.divw(5, 5, 6);
    a.cmpwi(5, 1); a.bge("rt_ms_ok"); a.li(5, 1); a.label("rt_ms_ok");
    a.stw(5, kMsOff, 2);
    a.li(6, 1000);
    a.divw(6, 6, 5);
    a.stw(6, kFpsOff, 2);

    // =========================================================================
    // BLIT (CopyBits + optional ditherCopy) + PLATINUM TOOLBAR + STATUS HUD
    // =========================================================================
    a.label("blit_and_hud");
    a.mr(3, 20); a.callTVector(impOff(13)); // SetPort

    a.addi(3, 2, kSrcRect); a.li(4, 0); a.li(5, 0); a.li(6, kRtW); a.li(7, kRtH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRect); a.li(4, 0); a.li(5, kToolbarH); a.mr(6, 21); a.addi(7, 22, -kStatusH);
    a.callTVector(impOff(14));
    a.li(7, 0);                      // srcCopy
    a.cmpwi(18, 0);
    a.beq("rt_mode_set");
    a.li(7, 64);                     // srcCopy + ditherCopy (4x4 Bayer + bilinear scaling!)
    a.label("rt_mode_set");
    a.addi(3, 24, 2); a.addi(4, 20, 2);
    a.addi(5, 2, kSrcRect); a.addi(6, 2, kRect);
    a.li(8, 0);
    a.callTVector(impOff(40));       // CopyBits

    a.addi(3, 2, kColToolbar); a.callTVector(impOff(21));
    a.addi(3, 2, kRect); a.li(4, 0); a.li(5, 0); a.mr(6, 21); a.li(7, kToolbarH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRect); a.callTVector(impOff(16)); // PaintRect toolbar
    a.addi(3, 2, kRect); a.li(4, 0); a.addi(5, 22, -kStatusH); a.mr(6, 21); a.mr(7, 22);
    a.callTVector(impOff(14));
    a.addi(3, 2, kRect); a.callTVector(impOff(16)); // PaintRect status bar
    a.addi(3, 2, kColHair); a.callTVector(impOff(21));
    a.li(3, 0); a.li(4, kToolbarH - 1); a.callTVector(impOff(19));
    a.mr(3, 21); a.li(4, kToolbarH - 1); a.callTVector(impOff(20));
    a.li(3, 0); a.addi(4, 22, -kStatusH); a.callTVector(impOff(19));
    a.mr(3, 21); a.addi(4, 22, -kStatusH); a.callTVector(impOff(20));

    a.li(3, 3); a.callTVector(impOff(22));  // Geneva
    a.li(3, 12); a.callTVector(impOff(23));

    // Toolbar button: label pointer in r27 (absolute), active when rTest != 0
    auto drawBtn = [&](int16_t l, int16_t r, uint32_t rTest, const std::string& pfx) {
        a.addi(3, 2, kRect); a.li(4, l); a.li(5, 5); a.li(6, r); a.li(7, 25);
        a.callTVector(impOff(14));
        if (rTest != 0) {
            a.cmpwi(rTest, 0);
            a.beq(pfx + "_off");
            a.addi(3, 2, kColBtnAct); a.callTVector(impOff(21));
            a.addi(3, 2, kRect); a.li(4, 8); a.li(5, 8); a.callTVector(impOff(18));
            a.addi(3, 2, kColBlack); a.callTVector(impOff(21));
            a.addi(3, 2, kRect); a.li(4, 8); a.li(5, 8); a.callTVector(impOff(17));
            a.addi(3, 2, kColWhite); a.callTVector(impOff(21));
            a.b(pfx + "_txt");
            a.label(pfx + "_off");
        }
        a.addi(3, 2, kColBtnFill); a.callTVector(impOff(21));
        a.addi(3, 2, kRect); a.li(4, 8); a.li(5, 8); a.callTVector(impOff(18));
        a.addi(3, 2, kColBlack); a.callTVector(impOff(21));
        a.addi(3, 2, kRect); a.li(4, 8); a.li(5, 8); a.callTVector(impOff(17));
        a.label(pfx + "_txt");
        a.li(3, static_cast<int16_t>(l + 9)); a.li(4, 19); a.callTVector(impOff(19));
        a.mr(3, 27); a.callTVector(impOff(24));
    };
    a.addi(27, 2, sBOrbit);
    drawBtn(8, 78, 16, "rb0");
    a.addi(27, 2, sBLight0);
    a.cmpwi(17, 1); a.bne("rt_lbl1"); a.addi(27, 2, sBLight1); a.label("rt_lbl1");
    a.cmpwi(17, 2); a.bne("rt_lbl2"); a.addi(27, 2, sBLight2); a.label("rt_lbl2");
    drawBtn(84, 200, 0, "rb1");
    a.addi(27, 2, sBDithOff);
    a.cmpwi(18, 0); a.beq("rt_lbl3"); a.addi(27, 2, sBDithOn); a.label("rt_lbl3");
    drawBtn(206, 306, 18, "rb2");
    a.addi(27, 2, sBReset);
    drawBtn(312, 372, 0, "rb3");

    // Status HUD: sprintf(&hud[1], fmt, lightName, ditherStr, ms, fps, rays)
    a.addi(5, 2, cLight0);
    a.cmpwi(17, 1); a.bne("rt_hn1"); a.addi(5, 2, cLight1); a.label("rt_hn1");
    a.cmpwi(17, 2); a.bne("rt_hn2"); a.addi(5, 2, cLight2); a.label("rt_hn2");
    a.addi(6, 2, cOff);
    a.cmpwi(18, 0); a.beq("rt_hd"); a.addi(6, 2, cOn); a.label("rt_hd");
    a.lwz(7, kMsOff, 2);
    a.lwz(8, kFpsOff, 2);
    a.lwz(9, kRaysOff, 2);
    a.addi(3, 2, static_cast<int16_t>(kHudBuf + 1));
    a.addi(4, 2, cHudFmt);
    a.callTVector(impOff(42)); // sprintf
    a.addi(3, 2, static_cast<int16_t>(kHudBuf + 1));
    a.callTVector(impOff(43)); // strlen
    a.cmpwi(3, 150); a.ble("rt_hud_len"); a.li(3, 150); a.label("rt_hud_len");
    a.stb(3, kHudBuf, 2);
    a.addi(3, 2, kColBlack); a.callTVector(impOff(21));
    a.li(3, 8); a.addi(4, 22, -6); a.callTVector(impOff(19));
    a.addi(3, 2, kHudBuf); a.callTVector(impOff(24));

    // =========================================================================
    // EVENT LOOP (auto-orbit, mouse-drag orbit, toolbar, menus, hotkeys)
    // =========================================================================
    a.label("ev_loop");
    a.li(3, -1); a.addi(4, 2, kEvt); a.li(5, 1); a.li(6, 0);
    a.callTVector(impOff(25)); // WaitNextEvent
    a.cmpwi(3, 0);
    a.beq("ev_idle");
    a.lhz(3, kEvt + 0, 2);
    a.cmpwi(3, 1); a.beq("ev_mousedown");
    a.cmpwi(3, 2); a.beq("ev_mouseup");
    a.cmpwi(3, 3); a.beq("ev_keydown");
    a.cmpwi(3, 5); a.beq("ev_keydown");
    a.cmpwi(3, 6); a.beq("ev_update");
    a.b("ev_loop");

    a.label("ev_mouseup");
    a.li(28, 0);
    a.b("ev_loop");

    a.label("ev_update");
    a.mr(3, 20); a.callTVector(impOff(26)); // BeginUpdate
    a.mr(3, 20); a.callTVector(impOff(27)); // EndUpdate
    a.b("blit_and_hud");

    a.label("ev_idle");
    a.cmpwi(28, 0);
    a.beq("ev_idle_orbit");
    a.callTVector(impOff(35)); // Button()
    a.cmpwi(3, 0);
    a.bne("ev_drag");
    a.li(28, 0);
    a.b("ev_loop");

    a.label("ev_drag");
    a.mr(3, 20); a.callTVector(impOff(13));
    a.addi(3, 2, kPt); a.callTVector(impOff(34)); // GetMouse
    a.lha(5, kPt + 2, 2);
    a.lwz(6, kLastDragX, 2);
    a.subf(7, 6, 5);
    a.cmpwi(7, 0);
    a.beq("ev_loop");
    a.stw(5, kLastDragX, 2);
    a.xoris(7, 7, 0x8000u);
    a.stw(7, static_cast<int16_t>(kIntCvt + 4), 2);
    a.lfd(1, kIntCvt, 2);
    a.lfd(2, kIntBias, 2);
    a.fsub(1, 1, 2);            // dx as double
    a.lfd(2, kDragScale, 2);
    a.lfd(3, kAngle, 2);
    a.fmadd(3, 1, 2, 3);
    a.stfd(3, kAngle, 2);
    a.b("render_frame");

    a.label("ev_idle_orbit");
    a.cmpwi(16, 0);
    a.beq("ev_loop");
    a.lfd(1, kAngle, 2); a.lfd(2, kAngleStep, 2); a.lfd(3, kTwoPi, 2);
    a.fadd(1, 1, 2);
    a.fcmpu(0, 1, 3); a.blt("rt_wrap_ok"); a.fsub(1, 1, 3); a.label("rt_wrap_ok");
    a.stfd(1, kAngle, 2);
    a.b("render_frame");

    // Keyboard shortcuts
    a.label("ev_keydown");
    a.lwz(5, kEvt + 2, 2);
    a.andi_(5, 5, 0xFFu);
    a.lhz(6, kEvt + 14, 2);
    a.andi_(3, 6, 0x0100u);
    a.cmpwi(3, 0);
    a.beq("rt_key_plain");
    a.mr(29, 5);
    a.mr(3, 5); a.callTVector(impOff(10)); // MenuKey
    a.cmpwi(3, 0); a.bne("dispatch_menu");
    a.mr(5, 29);
    a.label("rt_key_plain");
    a.cmpwi(5, 'o'); a.beq("act_orbit");
    a.cmpwi(5, 'O'); a.beq("act_orbit");
    a.cmpwi(5, 'l'); a.beq("act_light");
    a.cmpwi(5, 'L'); a.beq("act_light");
    a.cmpwi(5, 'd'); a.beq("act_dither");
    a.cmpwi(5, 'D'); a.beq("act_dither");
    a.cmpwi(5, 'r'); a.beq("act_reset");
    a.cmpwi(5, 'R'); a.beq("act_reset");
    a.cmpwi(5, 28);  a.beq("act_rot_l");
    a.cmpwi(5, 29);  a.beq("act_rot_r");
    a.cmpwi(5, 'q'); a.beq("do_exit");
    a.cmpwi(5, 'Q'); a.beq("do_exit");
    a.cmpwi(5, 27);  a.beq("do_exit");
    a.b("ev_loop");

    // Mouse down
    a.label("ev_mousedown");
    a.lwz(3, kEvt + 10, 2); a.addi(4, 2, kHitWin);
    a.callTVector(impOff(28)); // FindWindow
    a.mr(29, 3);
    a.cmpwi(29, 1); a.beq("do_menu");
    a.cmpwi(29, 6); a.beq("do_goaway");
    a.cmpwi(29, 4); a.beq("do_drag");
    a.cmpwi(29, 7); a.beq("do_zoom");
    a.cmpwi(29, 8); a.beq("do_zoom");
    a.cmpwi(29, 3); a.bne("ev_loop");
    a.mr(3, 20); a.callTVector(impOff(13));
    a.lwz(3, kEvt + 10, 2); a.stw(3, kPt, 2);
    a.addi(3, 2, kPt); a.callTVector(impOff(29)); // GlobalToLocal
    a.lha(30, kPt + 0, 2); // localY
    a.lha(29, kPt + 2, 2); // localX
    a.cmpwi(30, kToolbarH);
    a.bge("rt_click_vp");
    a.cmpwi(29, 80);  a.blt("act_orbit");
    a.cmpwi(29, 203); a.blt("act_light");
    a.cmpwi(29, 309); a.blt("act_dither");
    a.cmpwi(29, 375); a.blt("act_reset");
    a.b("ev_loop");
    a.label("rt_click_vp");
    a.li(28, 1);
    a.stw(29, kLastDragX, 2);
    a.b("ev_loop");

    // Menus
    a.label("do_menu");
    a.lwz(3, kEvt + 10, 2); a.callTVector(impOff(9)); // MenuSelect
    a.label("dispatch_menu");
    a.mr(29, 3);
    a.li(3, 0); a.callTVector(impOff(11)); // HiliteMenu(0)
    a.cmpwi(29, 0); a.beq("ev_loop");
    a.srwi16(30, 29); a.andi_(31, 29, 0xFFFFu);
    a.cmpwi(30, 129); a.beq("rt_m_file");
    a.cmpwi(30, 130); a.beq("rt_m_view");
    a.b("ev_loop");
    a.label("rt_m_file");
    a.cmpwi(31, 1); a.beq("act_reset");
    a.cmpwi(31, 3); a.beq("do_exit");
    a.b("ev_loop");
    a.label("rt_m_view");
    a.cmpwi(31, 1); a.beq("act_orbit");
    a.cmpwi(31, 2); a.beq("act_light");
    a.cmpwi(31, 3); a.beq("act_dither");
    a.b("ev_loop");

    // Actions
    a.label("act_orbit");
    a.cmpwi(16, 0); a.beq("rt_orbit_on");
    a.li(16, 0); a.b("blit_and_hud");
    a.label("rt_orbit_on");
    a.li(16, 1); a.b("blit_and_hud");
    a.label("act_light");
    a.addi(17, 17, 1);
    a.cmpwi(17, 3); a.blt("render_frame");
    a.li(17, 0); a.b("render_frame");
    a.label("act_dither");
    a.cmpwi(18, 0); a.beq("rt_dither_on");
    a.li(18, 0); a.b("blit_and_hud");
    a.label("rt_dither_on");
    a.li(18, 1); a.b("blit_and_hud");
    a.label("act_reset");
    a.lfd(1, kInitAngle, 2); a.stfd(1, kAngle, 2);
    a.li(16, 1); a.li(17, 0); a.li(18, 1);
    a.b("render_frame");
    a.label("act_rot_l");
    a.lfd(1, kAngle, 2); a.lfd(2, kRotStep, 2); a.fsub(1, 1, 2); a.stfd(1, kAngle, 2);
    a.b("render_frame");
    a.label("act_rot_r");
    a.lfd(1, kAngle, 2); a.lfd(2, kRotStep, 2); a.fadd(1, 1, 2); a.stfd(1, kAngle, 2);
    a.b("render_frame");

    // Window management
    a.label("do_drag");
    a.lwz(3, kHitWin, 2); a.lwz(4, kEvt + 10, 2); a.addi(5, 23, 86);
    a.callTVector(impOff(30));
    a.b("blit_and_hud");
    a.label("do_zoom");
    a.lwz(3, kHitWin, 2); a.lwz(4, kEvt + 10, 2); a.mr(5, 29);
    a.callTVector(impOff(32)); // TrackBox
    a.cmpwi(3, 0); a.beq("ev_loop");
    a.lwz(3, kHitWin, 2); a.mr(4, 29); a.li(5, 1);
    a.callTVector(impOff(33)); // ZoomWindow
    a.lha(3, 18, 20); a.lha(4, 22, 20); a.subf(21, 3, 4);
    a.lha(3, 16, 20); a.lha(4, 20, 20); a.subf(22, 3, 4);
    a.b("blit_and_hud");
    a.label("do_goaway");
    a.lwz(3, kHitWin, 2); a.lwz(4, kEvt + 10, 2);
    a.callTVector(impOff(31));
    a.cmpwi(3, 0); a.bne("do_exit");
    a.b("ev_loop");

    a.label("do_exit");
    a.callTVector(impOff(36)); // ExitToShell
    a.blr();

    // =========================================================================
    // rt_isect: nearest hit for ray O = (f1,f2,f3), D = (f4,f5,f6) [preserved]
    //   -> r3 = hit id (-1 none, 0 floor, 1..N sphere), r4 = sphere record, f7 = t
    //   clobbers f0, f8..f13, r5, r6; counts rays in r19
    // =========================================================================
    a.label("rt_isect");
    a.addi(19, 19, 1);
    a.lfd(7, kBig, 2);
    a.li(3, -1);
    a.lfd(0, kNegTiny, 2);
    a.fcmpu(0, 5, 0);
    a.bge("rt_is_sph");
    a.fdiv(8, 2, 5); a.fneg(8, 8);       // t = -Oy / Dy
    a.lfd(0, kEps, 2);
    a.fcmpu(0, 8, 0);
    a.ble("rt_is_sph");
    a.fmr(7, 8);
    a.li(3, 0);
    a.label("rt_is_sph");
    a.addi(5, 2, kSphOff);
    a.li(6, 1);
    a.label("rt_is_loop");
    a.lfd(8, 0, 5);   a.fsub(8, 1, 8);
    a.lfd(9, 8, 5);   a.fsub(9, 2, 9);
    a.lfd(10, 16, 5); a.fsub(10, 3, 10);
    a.fmul(11, 8, 4); a.fmadd(11, 9, 5, 11); a.fmadd(11, 10, 6, 11); // b = oc.D
    a.lfd(0, kZero, 2);
    a.fcmpu(0, 11, 0);
    a.bge("rt_is_next");
    a.fmul(12, 8, 8); a.fmadd(12, 9, 9, 12); a.fmadd(12, 10, 10, 12);
    a.lfd(13, 24, 5); a.fsub(12, 12, 13);                            // c = oc.oc - r^2
    a.fmsub(13, 11, 11, 12);                                         // disc = b*b - c (fmsub!)
    a.fcmpu(0, 13, 0);
    a.ble("rt_is_next");
    a.fsqrt(13, 13);                                                 // genuine PPC fsqrt!
    a.fadd(8, 11, 13); a.fneg(8, 8);                                 // t = -b - sqrt(disc)
    a.lfd(0, kEps, 2);
    a.fcmpu(0, 8, 0);
    a.ble("rt_is_next");
    a.fcmpu(0, 8, 7);
    a.bge("rt_is_next");
    a.fmr(7, 8);
    a.mr(3, 6);
    a.mr(4, 5);
    a.label("rt_is_next");
    a.addi(5, 5, kSphStride);
    a.addi(6, 6, 1);
    a.cmpwi(6, static_cast<int16_t>(kNumSph + 1));
    a.blt("rt_is_loop");
    a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("Raytracer (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// =============================================================================
// Built-in PowerPC FPU + MathLib::sin + SoundLib Synth & Oscilloscope (PPC)
// =============================================================================
bool buildSynthPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    const std::vector<std::pair<const char*, uint8_t>> imps = {
        {"InitGraf",          kPEFTVectorSymbol}, // 0
        {"InitFonts",         kPEFTVectorSymbol}, // 1
        {"InitWindows",       kPEFTVectorSymbol}, // 2
        {"InitMenus",         kPEFTVectorSymbol}, // 3
        {"InitCursor",        kPEFTVectorSymbol}, // 4
        {"NewMenu",           kPEFTVectorSymbol}, // 5
        {"AppendMenu",        kPEFTVectorSymbol}, // 6
        {"InsertMenu",        kPEFTVectorSymbol}, // 7
        {"DrawMenuBar",       kPEFTVectorSymbol}, // 8
        {"MenuSelect",        kPEFTVectorSymbol}, // 9
        {"MenuKey",           kPEFTVectorSymbol}, // 10
        {"HiliteMenu",        kPEFTVectorSymbol}, // 11
        {"NewCWindow",        kPEFTVectorSymbol}, // 12
        {"SetPort",           kPEFTVectorSymbol}, // 13
        {"SetRect",           kPEFTVectorSymbol}, // 14
        {"EraseRect",         kPEFTVectorSymbol}, // 15
        {"PaintRect",         kPEFTVectorSymbol}, // 16
        {"FrameRect",         kPEFTVectorSymbol}, // 17
        {"FrameRoundRect",    kPEFTVectorSymbol}, // 18
        {"PaintRoundRect",    kPEFTVectorSymbol}, // 19
        {"MoveTo",            kPEFTVectorSymbol}, // 20
        {"LineTo",            kPEFTVectorSymbol}, // 21
        {"RGBForeColor",      kPEFTVectorSymbol}, // 22
        {"TextFont",          kPEFTVectorSymbol}, // 23
        {"TextSize",          kPEFTVectorSymbol}, // 24
        {"DrawString",        kPEFTVectorSymbol}, // 25
        {"WaitNextEvent",     kPEFTVectorSymbol}, // 26
        {"BeginUpdate",       kPEFTVectorSymbol}, // 27
        {"EndUpdate",         kPEFTVectorSymbol}, // 28
        {"FindWindow",        kPEFTVectorSymbol}, // 29
        {"GlobalToLocal",     kPEFTVectorSymbol}, // 30
        {"DragWindow",        kPEFTVectorSymbol}, // 31
        {"TrackGoAway",       kPEFTVectorSymbol}, // 32
        {"ExitToShell",       kPEFTVectorSymbol}, // 33
        {"SndNewChannel",     kPEFTVectorSymbol}, // 34
        {"SndDoCommand",      kPEFTVectorSymbol}, // 35
        {"SndDisposeChannel", kPEFTVectorSymbol}, // 36
        {"sin",               kPEFTVectorSymbol}, // 37
        {"sprintf",           kPEFTVectorSymbol}, // 38
        {"strlen",            kPEFTVectorSymbol}, // 39
        {"qd",                kPEFDataSymbol},    // 40
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    constexpr int16_t kWinW    = 560;
    constexpr int16_t kWinH    = 380;
    constexpr int16_t kNumPcm  = 4410; // 0.20s @ 22050 Hz
    constexpr int16_t kScopeX  = 12;
    constexpr int16_t kScopeY  = 38;
    constexpr int16_t kScopeW  = 356;
    constexpr int16_t kScopeH  = 178;
    constexpr int16_t kScopePts = 340;
    constexpr int16_t kSpecX   = 380;
    constexpr int16_t kSpecY   = 38;
    constexpr int16_t kSpecW   = 168;
    constexpr int16_t kSpecH   = 178;
    constexpr int16_t kPianoX  = 12;
    constexpr int16_t kPianoY  = 230;
    constexpr int16_t kKeyW    = 67;
    constexpr int16_t kKeyH    = 134;

    // ---- RTOC Data Layout (imports occupy 8..171) ----
    constexpr int16_t kZero      = 176;
    constexpr int16_t kOne       = 184;
    constexpr int16_t kNegOne    = 192;
    constexpr int16_t kTwo       = 200;
    constexpr int16_t kThree     = 208;
    constexpr int16_t kFour      = 216;
    constexpr int16_t kHalf      = 224;
    constexpr int16_t kTwoPi     = 232;
    constexpr int16_t kBiasPos   = 240; // 2^52 = 4503599627370496.0
    constexpr int16_t kSampleRate= 248; // 22050.0
    constexpr int16_t kNumPcmD   = 256; // 4410.0
    constexpr int16_t kAmp96     = 264; // 96.0
    constexpr int16_t kMid128    = 272; // 128.0
    constexpr int16_t kScopeAmp  = 280; // 68.0
    constexpr int16_t kScopeMidY = 288; // 127.0
    constexpr int16_t kScopeCyc  = 296; // 2.0 / 340.0
    constexpr int16_t kBarMaxH   = 304; // 134.0
    constexpr int16_t kFreqTbl   = 312; // 8 doubles (64B -> 376)

    constexpr int16_t kCurWave   = 376; // int32: 0=Sine,1=Square,2=Saw,3=Triangle
    constexpr int16_t kCurNote   = 380; // int32: 0..7 = C4..C5
    constexpr int16_t kWinPtr    = 384; // WindowPtr
    constexpr int16_t kSndChan   = 388; // SndChannelPtr
    constexpr int16_t kOutWin    = 392; // FindWindow out
    constexpr int16_t kTmpDbl    = 400; // 8B scratch
    constexpr int16_t kEvt       = 408; // 16B EventRecord
    constexpr int16_t kRect      = 424; // 8B Rect
    constexpr int16_t kRGB       = 432; // 6B RGBColor
    constexpr int16_t kPt        = 440; // 4B Point
    constexpr int16_t kSndCmd    = 448; // 8B SndCommand
    constexpr int16_t kCStr      = 456; // 64B sprintf buffer
    constexpr int16_t kPStr      = 520; // 68B Pascal buffer

    // Strings (fixed strides for easy indexing)
    constexpr int16_t kStrTitle     = 592; // Pascal
    constexpr int16_t kStrApple     = 624;
    constexpr int16_t kStrAppleIt   = 632;
    constexpr int16_t kStrFile      = 664;
    constexpr int16_t kStrFileIt    = 672;
    constexpr int16_t kStrWave      = 688;
    constexpr int16_t kStrWaveIt    = 696;
    constexpr int16_t kStrTone      = 736;
    constexpr int16_t kStrToneIt    = 744;
    constexpr int16_t kStrHudFmt    = 776; // C "%s  %.1f Hz  %s"
    constexpr int16_t kStrScopeLbl  = 808; // Pascal
    constexpr int16_t kStrSpecLbl   = 840; // Pascal
    constexpr int16_t kStrHint      = 872; // Pascal
    constexpr int16_t kWaveBtnStr   = 928; // 4 x 16B Pascal
    constexpr int16_t kWaveNameC    = 992; // 4 x 12B C strings
    constexpr int16_t kNoteNameStr  = 1040; // 8 x 4B Pascal + 8 x 4B C? Use 8 x 4B C (for sprintf) + 8 x 4B Pascal
    constexpr int16_t kNoteNameC    = 1072; // 8 x 4B C
    constexpr int16_t kKeyLblStr    = 1104; // 8 x 4B Pascal
    constexpr int16_t kStdSH        = 1136; // 22B stdSH header + kNumPcm bytes (4410B) -> ends at 5568
    constexpr int16_t kDataSize     = static_cast<int16_t>(kStdSH + 22 + kNumPcm + 8);

    std::vector<uint8_t> data(static_cast<size_t>(kDataSize), 0u);
    auto putBE16 = [&](int16_t off, uint16_t v) {
        data[off]     = static_cast<uint8_t>(v >> 8);
        data[off + 1] = static_cast<uint8_t>(v & 0xFFu);
    };
    auto putBE32 = [&](int16_t off, uint32_t v) {
        data[off]     = static_cast<uint8_t>(v >> 24);
        data[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        data[off + 2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        data[off + 3] = static_cast<uint8_t>(v & 0xFFu);
    };
    auto putF64 = [&](int16_t off, double d) {
        uint64_t u = 0; std::memcpy(&u, &d, 8);
        putBE32(off, static_cast<uint32_t>(u >> 32));
        putBE32(static_cast<int16_t>(off + 4), static_cast<uint32_t>(u & 0xFFFFFFFFu));
    };
    auto putPStr = [&](int16_t off, const std::string& s) {
        data[off] = static_cast<uint8_t>(s.size());
        std::memcpy(data.data() + off + 1, s.data(), s.size());
    };
    auto putCStr = [&](int16_t off, const std::string& s) {
        std::memcpy(data.data() + off, s.data(), s.size());
        data[off + static_cast<int16_t>(s.size())] = 0;
    };

    putF64(kZero,       0.0);
    putF64(kOne,        1.0);
    putF64(kNegOne,    -1.0);
    putF64(kTwo,        2.0);
    putF64(kThree,      3.0);
    putF64(kFour,       4.0);
    putF64(kHalf,       0.5);
    putF64(kTwoPi,      6.28318530717958647692);
    putF64(kBiasPos,    4503599627370496.0);
    putF64(kSampleRate, 22050.0);
    putF64(kNumPcmD,    static_cast<double>(kNumPcm));
    putF64(kAmp96,      96.0);
    putF64(kMid128,     128.0);
    putF64(kScopeAmp,   66.0);
    putF64(kScopeMidY,  127.0);
    putF64(kScopeCyc,   2.0 / static_cast<double>(kScopePts));
    putF64(kBarMaxH,    134.0);

    static constexpr double kFreqs[8] = {
        261.6256, 293.6648, 329.6276, 349.2282, 391.9954, 440.0000, 493.8833, 523.2511
    };
    for (int i = 0; i < 8; ++i) putF64(static_cast<int16_t>(kFreqTbl + i * 8), kFreqs[i]);

    putBE32(kCurWave, 0u); // Sine
    putBE32(kCurNote, 5u); // A4 (440.0 Hz)

    putPStr(kStrTitle,    "Synth & Oscilloscope (PPC)");
    putPStr(kStrApple,    "\x14");
    putPStr(kStrAppleIt,  "About Synth (PPC)...");
    putPStr(kStrFile,     "File");
    putPStr(kStrFileIt,   "Quit/Q");
    putPStr(kStrWave,     "Wave");
    putPStr(kStrWaveIt,   "Sine/1;Square/2;Sawtooth/3;Triangle/4");
    putPStr(kStrTone,     "Tone");
    putPStr(kStrToneIt,   "Replay;C4;E4;G4;A4");
    putCStr(kStrHudFmt,   "%s  %.1f Hz  %s");
    putPStr(kStrScopeLbl, "SCOPE  22050 Hz  PPC FPU");
    putPStr(kStrSpecLbl,  "HARMONICS (1..16)");
    putPStr(kStrHint,     "Keys: A-K Note | 1-4 Wave | Space Replay | Q Quit");

    static const char* const kWBtn[4]  = {"1: Sine", "2: Square", "3: Saw", "4: Tri"};
    static const char* const kWName[4] = {"SINE", "SQUARE", "SAW", "TRIANGLE"};
    for (int i = 0; i < 4; ++i) {
        putPStr(static_cast<int16_t>(kWaveBtnStr + i * 16), kWBtn[i]);
        putCStr(static_cast<int16_t>(kWaveNameC  + i * 12), kWName[i]);
    }
    static const char* const kNName[8] = {"C4", "D4", "E4", "F4", "G4", "A4", "B4", "C5"};
    static const char* const kKName[8] = {"A", "S", "D", "F", "G", "H", "J", "K"};
    for (int i = 0; i < 8; ++i) {
        putPStr(static_cast<int16_t>(kNoteNameStr + i * 4), kNName[i]);
        putCStr(static_cast<int16_t>(kNoteNameC   + i * 4), kNName[i]);
        putPStr(static_cast<int16_t>(kKeyLblStr   + i * 4), kKName[i]);
    }

    // 22-byte stdSH SoundHeader (inline PCM at +22)
    putBE32(kStdSH + 0,  0u); // inline
    putBE32(kStdSH + 4,  static_cast<uint32_t>(kNumPcm));
    putBE32(kStdSH + 8,  22050u << 16); // sampleRate Fixed
    putBE32(kStdSH + 12, 0u);
    putBE32(kStdSH + 16, 0u);
    data[kStdSH + 20] = 0u;  // stdSH
    data[kStdSH + 21] = 60u; // middle C baseFrequency
    putBE16(kSndCmd + 0, 81u); // bufferCmd
    putBE16(kSndCmd + 2, 0u);

    PPCAsm a;
    auto i2d = [&](uint32_t fd, uint32_t rVal, uint32_t rScr) {
        a.lis(rScr, 0x4330);
        a.stw(rScr, kTmpDbl, 2);
        a.stw(rVal, static_cast<int16_t>(kTmpDbl + 4), 2);
        a.lfd(fd, kTmpDbl, 2);
        a.lfd(0, kBiasPos, 2);
        a.fsub(fd, fd, 0);
    };
    auto setRGB = [&](uint16_t r, uint16_t g, uint16_t b) {
        a.li(0, static_cast<int16_t>(r)); a.sth(0, kRGB, 2);
        a.li(0, static_cast<int16_t>(g)); a.sth(0, static_cast<int16_t>(kRGB + 2), 2);
        a.li(0, static_cast<int16_t>(b)); a.sth(0, static_cast<int16_t>(kRGB + 4), 2);
        a.addi(3, 2, kRGB);
        a.callTVector(impOff(22)); // RGBForeColor
    };
    auto setRect = [&](int16_t l, int16_t t, int16_t r, int16_t b) {
        a.addi(3, 2, kRect);
        a.li(4, l); a.li(5, t); a.li(6, r); a.li(7, b);
        a.callTVector(impOff(14)); // SetRect
    };
    auto paintRect = [&](int16_t l, int16_t t, int16_t r, int16_t b) {
        setRect(l, t, r, b);
        a.addi(3, 2, kRect);
        a.callTVector(impOff(16)); // PaintRect
    };
    auto frameRect = [&](int16_t l, int16_t t, int16_t r, int16_t b) {
        setRect(l, t, r, b);
        a.addi(3, 2, kRect);
        a.callTVector(impOff(17)); // FrameRect
    };

    // =========================================================================
    // main()
    // =========================================================================
    a.mflr(0);
    a.stw(0, 8, 1);
    a.stwu(1, -128, 1);

    // Init Toolbox
    a.lwz(3, impOff(40), 2);
    a.addi(3, 3, 202);
    a.callTVector(impOff(0));  // InitGraf(&qd.thePort)
    a.callTVector(impOff(1));  // InitFonts
    a.callTVector(impOff(2));  // InitWindows
    a.callTVector(impOff(3));  // InitMenus
    a.callTVector(impOff(4));  // InitCursor

    // Build menus: Apple(1), File(2), Wave(3), Tone(4)
    auto addMenu = [&](int16_t id, int16_t titleOff, int16_t itemsOff) {
        a.li(3, id); a.addi(4, 2, titleOff); a.callTVector(impOff(5)); // NewMenu
        a.mr(14, 3);
        a.mr(3, 14); a.addi(4, 2, itemsOff); a.callTVector(impOff(6)); // AppendMenu
        a.mr(3, 14); a.li(4, 0); a.callTVector(impOff(7));             // InsertMenu
    };
    addMenu(1, kStrApple, kStrAppleIt);
    addMenu(2, kStrFile,  kStrFileIt);
    addMenu(3, kStrWave,  kStrWaveIt);
    addMenu(4, kStrTone,  kStrToneIt);
    a.callTVector(impOff(8)); // DrawMenuBar

    // NewCWindow(0, {42,40,422,600}, title, true, 0, -1, true, 0)
    setRect(40, 42, static_cast<int16_t>(40 + kWinW), static_cast<int16_t>(42 + kWinH));
    a.li(3, 0);
    a.addi(4, 2, kRect);
    a.addi(5, 2, kStrTitle);
    a.li(6, 1);
    a.li(7, 0);
    a.li(8, -1);
    a.li(9, 1);
    a.li(10, 0);
    a.callTVector(impOff(12)); // NewCWindow
    a.stw(3, kWinPtr, 2);
    a.callTVector(impOff(13)); // SetPort

    // Open SoundLib channel: SndNewChannel(&kSndChan, 5 /*sampledSynth*/, 0x0080 /*initMono*/, 0)
    a.addi(3, 2, kSndChan);
    a.li(4, 5);
    a.li(5, 0x0080);
    a.li(6, 0);
    a.callTVector(impOff(34)); // SndNewChannel

    // Initial synth + playback + render
    a.bl("synth_and_play");
    a.bl("draw_ui");

    // Event loop
    a.label("ev_loop");
    a.li(3, -1); // everyEvent
    a.addi(4, 2, kEvt);
    a.li(5, 2);  // sleep
    a.li(6, 0);
    a.callTVector(impOff(26)); // WaitNextEvent
    a.cmpwi(3, 0);
    a.beq("ev_loop");

    a.lhz(3, kEvt, 2);
    a.cmpwi(3, 1); a.beq("ev_mousedown");
    a.cmpwi(3, 3); a.beq("ev_keydown");
    a.cmpwi(3, 5); a.beq("ev_keydown");
    a.cmpwi(3, 6); a.beq("ev_update");
    a.b("ev_loop");

    a.label("ev_update");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13)); // SetPort
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(27)); // BeginUpdate
    a.bl("draw_ui");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(28)); // EndUpdate
    a.b("ev_loop");

    a.label("ev_mousedown");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.addi(4, 2, kOutWin);
    a.callTVector(impOff(29)); // FindWindow
    a.cmpwi(3, 1); a.beq("md_menu");
    a.cmpwi(3, 3); a.beq("md_content");
    a.cmpwi(3, 4); a.beq("md_drag");
    a.cmpwi(3, 6); a.beq("md_goaway");
    a.b("ev_loop");

    a.label("md_drag");
    a.lwz(3, kOutWin, 2);
    a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    setRect(0, 20, 640, 480);
    a.addi(5, 2, kRect);
    a.callTVector(impOff(31)); // DragWindow
    a.b("ev_loop");

    a.label("md_goaway");
    a.lwz(3, kOutWin, 2);
    a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(32)); // TrackGoAway
    a.cmpwi(3, 0);
    a.bne("do_quit");
    a.b("ev_loop");

    a.label("md_menu");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(9)); // MenuSelect
    a.bl("handle_menu");
    a.b("ev_loop");

    a.label("md_content");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13)); // SetPort
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.stw(3, kPt, 2);
    a.addi(3, 2, kPt);
    a.callTVector(impOff(30)); // GlobalToLocal
    a.lha(14, kPt, 2); // y
    a.lha(15, static_cast<int16_t>(kPt + 2), 2); // x

    // Check waveform buttons (y in [5..24])
    a.cmpwi(14, 5);  a.blt("md_chk_piano");
    a.cmpwi(14, 24); a.bgt("md_chk_piano");
    a.cmpwi(15, 10); a.blt("ev_loop");
    a.cmpwi(15, 92); a.bgt("md_wb1"); a.li(3, 0); a.b("md_set_wave");
    a.label("md_wb1");
    a.cmpwi(15, 98);  a.blt("ev_loop");
    a.cmpwi(15, 184); a.bgt("md_wb2"); a.li(3, 1); a.b("md_set_wave");
    a.label("md_wb2");
    a.cmpwi(15, 190); a.blt("ev_loop");
    a.cmpwi(15, 268); a.bgt("md_wb3"); a.li(3, 2); a.b("md_set_wave");
    a.label("md_wb3");
    a.cmpwi(15, 274); a.blt("ev_loop");
    a.cmpwi(15, 364); a.bgt("ev_loop"); a.li(3, 3);
    a.label("md_set_wave");
    a.stw(3, kCurWave, 2);
    a.bl("synth_and_play");
    a.bl("draw_ui");
    a.b("ev_loop");

    // Check 8-key piano (x in [12..547], y in [230..364])
    a.label("md_chk_piano");
    a.cmpwi(14, kPianoY); a.blt("ev_loop");
    a.cmpwi(14, static_cast<int16_t>(kPianoY + kKeyH)); a.bgt("ev_loop");
    a.cmpwi(15, kPianoX); a.blt("ev_loop");
    a.cmpwi(15, static_cast<int16_t>(kPianoX + 8 * kKeyW)); a.bge("ev_loop");
    a.addi(15, 15, static_cast<int16_t>(-kPianoX));
    a.li(4, kKeyW);
    a.divw(3, 15, 4);
    a.stw(3, kCurNote, 2);
    a.bl("synth_and_play");
    a.bl("draw_ui");
    a.b("ev_loop");

    a.label("ev_keydown");
    a.lwz(14, static_cast<int16_t>(kEvt + 2), 2);
    a.andi_(14, 14, 0xFF);
    a.lhz(15, static_cast<int16_t>(kEvt + 14), 2);
    a.andi_(15, 15, 0x0100); // cmdKey
    a.cmpwi(15, 0);
    a.beq("kd_plain");
    a.mr(3, 14);
    a.callTVector(impOff(10)); // MenuKey
    a.bl("handle_menu");
    a.b("ev_loop");

    a.label("kd_plain");
    // Quit on q / Q / Esc
    a.cmpwi(14, 'q'); a.beq("do_quit");
    a.cmpwi(14, 'Q'); a.beq("do_quit");
    a.cmpwi(14, 27);  a.beq("do_quit");
    // Replay on Space
    a.cmpwi(14, ' '); a.beq("kd_replay");
    // Waveforms 1..4
    a.cmpwi(14, '1'); a.beq("kd_w0");
    a.cmpwi(14, '2'); a.beq("kd_w1");
    a.cmpwi(14, '3'); a.beq("kd_w2");
    a.cmpwi(14, '4'); a.beq("kd_w3");
    // Notes A S D F G H J K (lower/upper)
    static const char kKeysLo[8] = {'a', 's', 'd', 'f', 'g', 'h', 'j', 'k'};
    static const char kKeysHi[8] = {'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K'};
    for (int i = 0; i < 8; ++i) {
        std::string lbl = "kd_n" + std::to_string(i);
        a.cmpwi(14, kKeysLo[i]); a.beq(lbl);
        a.cmpwi(14, kKeysHi[i]); a.beq(lbl);
    }
    a.b("ev_loop");

    a.label("kd_replay");
    a.bl("synth_and_play");
    a.b("ev_loop");

    for (int i = 0; i < 4; ++i) {
        a.label("kd_w" + std::to_string(i));
        a.li(3, static_cast<int16_t>(i));
        a.b("md_set_wave");
    }
    for (int i = 0; i < 8; ++i) {
        a.label("kd_n" + std::to_string(i));
        a.li(3, static_cast<int16_t>(i));
        a.stw(3, kCurNote, 2);
        a.bl("synth_and_play");
        a.bl("draw_ui");
        a.b("ev_loop");
    }

    // Menu dispatch subroutine (r3 = (menuID << 16) | item)
    a.label("handle_menu");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.srwi16(14, 3);
    a.andi_(15, 3, 0xFFFF);
    a.cmpwi(14, 2); a.bne("hm_wave");
    a.cmpwi(15, 1); a.beq("do_quit");
    a.b("hm_done");
    a.label("hm_wave");
    a.cmpwi(14, 3); a.bne("hm_tone");
    a.cmpwi(15, 1); a.blt("hm_done");
    a.cmpwi(15, 4); a.bgt("hm_done");
    a.addi(3, 15, -1);
    a.stw(3, kCurWave, 2);
    a.bl("synth_and_play");
    a.bl("draw_ui");
    a.b("hm_done");
    a.label("hm_tone");
    a.cmpwi(14, 4); a.bne("hm_done");
    a.cmpwi(15, 1); a.beq("hm_replay");
    a.cmpwi(15, 2); a.beq("hm_c4");
    a.cmpwi(15, 3); a.beq("hm_e4");
    a.cmpwi(15, 4); a.beq("hm_g4");
    a.cmpwi(15, 5); a.beq("hm_a4");
    a.b("hm_done");
    a.label("hm_replay"); a.bl("synth_and_play"); a.b("hm_done");
    a.label("hm_c4"); a.li(3, 0); a.b("hm_set_note");
    a.label("hm_e4"); a.li(3, 2); a.b("hm_set_note");
    a.label("hm_g4"); a.li(3, 4); a.b("hm_set_note");
    a.label("hm_a4"); a.li(3, 5);
    a.label("hm_set_note");
    a.stw(3, kCurNote, 2);
    a.bl("synth_and_play");
    a.bl("draw_ui");
    a.label("hm_done");
    a.li(3, 0); a.callTVector(impOff(11)); // HiliteMenu(0)
    a.addi(1, 1, 64); a.lwz(0, 8, 1);
    a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); // mtlr r0
    a.blr();

    a.label("do_quit");
    a.lwz(3, kSndChan, 2);
    a.cmpwi(3, 0);
    a.beq("dq_exit");
    a.li(4, 1);
    a.callTVector(impOff(36)); // SndDisposeChannel
    a.label("dq_exit");
    a.callTVector(impOff(33)); // ExitToShell
    a.addi(1, 1, 128);
    a.lwz(0, 8, 1);
    a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); // mtlr r0
    a.blr();

    // =========================================================================
    // eval_wave(f1 = phase >= 0) -> f1 in [-1.0, +1.0] (PPC FPU + MathLib::sin)
    // =========================================================================
    a.label("eval_wave");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    // Wrap phase to [0, 1): frac = phase - trunc(phase)
    a.fctiwz(0, 1);
    a.stfd(0, kTmpDbl, 2);
    a.lwz(4, static_cast<int16_t>(kTmpDbl + 4), 2);
    i2d(2, 4, 5);
    a.fsub(1, 1, 2);

    a.lwz(3, kCurWave, 2);
    a.cmpwi(3, 0); a.beq("ew_sine");
    a.cmpwi(3, 1); a.beq("ew_square");
    a.cmpwi(3, 2); a.beq("ew_saw");
    // Triangle: phase < 0.5 ? (4*phase - 1) : (3 - 4*phase)
    a.lfd(0, kHalf, 2);
    a.fcmpu(0, 1, 0);
    a.blt("ew_tri_up");
    a.lfd(0, kFour, 2); a.lfd(2, kThree, 2);
    a.fnmsub(1, 1, 0, 2); // 3 - 4*phase
    a.b("ew_done");
    a.label("ew_tri_up");
    a.lfd(0, kFour, 2); a.lfd(2, kOne, 2);
    a.fmsub(1, 1, 0, 2);  // 4*phase - 1
    a.b("ew_done");

    a.label("ew_sine");
    a.lfd(0, kTwoPi, 2);
    a.fmul(1, 1, 0);
    a.callTVector(impOff(37)); // MathLib::sin(2*pi*phase)
    a.b("ew_done");

    a.label("ew_square");
    a.lfd(0, kHalf, 2);
    a.fcmpu(0, 1, 0);
    a.blt("ew_sq_hi");
    a.lfd(1, kNegOne, 2);
    a.b("ew_done");
    a.label("ew_sq_hi");
    a.lfd(1, kOne, 2);
    a.b("ew_done");

    a.label("ew_saw");
    a.lfd(0, kTwo, 2); a.lfd(2, kOne, 2);
    a.fmsub(1, 1, 0, 2); // 2*phase - 1

    a.label("ew_done");
    a.addi(1, 1, 64); a.lwz(0, 8, 1);
    a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); // mtlr r0
    a.blr();

    // =========================================================================
    // synth_and_play(): synthesize kNumPcm samples into stdSH + SndDoCommand
    // =========================================================================
    a.label("synth_and_play");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kCurNote, 2);
    a.slwi(3, 3, 3); // * 8
    a.addi(4, 2, kFreqTbl);
    a.add(4, 4, 3);
    a.lfd(14, 0, 4); // f14 = freqHz
    a.lfd(15, kSampleRate, 2);
    a.fdiv(14, 14, 15); // f14 = phaseInc = freq / 22050
    a.lfd(15, kZero, 2); // f15 = phase = 0
    a.lfd(16, kNumPcmD, 2);
    a.li(16, 0); // i = 0
    a.addi(17, 2, static_cast<int16_t>(kStdSH + 22)); // pcm base
    a.label("sp_loop");
    a.fmr(1, 15);
    a.bl("eval_wave"); // f1 in [-1, 1]
    // Fade-out envelope: env = 1 - i / N
    i2d(2, 16, 5);
    a.fdiv(2, 2, 16);
    a.lfd(0, kOne, 2);
    a.fsub(2, 0, 2);
    a.fmul(1, 1, 2);
    // sample = 128 + wave * env * 96
    a.lfd(0, kAmp96, 2);
    a.lfd(2, kMid128, 2);
    a.fmadd(1, 1, 0, 2);
    a.fctiwz(1, 1);
    a.stfd(1, kTmpDbl, 2);
    a.lwz(3, static_cast<int16_t>(kTmpDbl + 4), 2);
    a.stbx(3, 17, 16);
    a.fadd(15, 15, 14);
    a.addi(16, 16, 1);
    a.cmpwi(16, kNumPcm);
    a.blt("sp_loop");

    // Issue SndDoCommand(chan, &kSndCmd, false)
    a.lwz(3, kSndChan, 2);
    a.cmpwi(3, 0);
    a.beq("sp_done");
    a.addi(4, 2, kStdSH);
    a.stw(4, static_cast<int16_t>(kSndCmd + 4), 2);
    a.addi(4, 2, kSndCmd);
    a.li(5, 0);
    a.callTVector(impOff(35)); // SndDoCommand
    a.label("sp_done");
    a.addi(1, 1, 64); a.lwz(0, 8, 1);
    a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); // mtlr r0
    a.blr();

    // =========================================================================
    // c2p_draw(): convert kCStr (C string) to kPStr (Pascal) and DrawString
    // =========================================================================
    a.label("c2p_draw");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.addi(3, 2, kCStr);
    a.callTVector(impOff(39)); // strlen
    a.cmpwi(3, 60);
    a.ble("c2p_ok");
    a.li(3, 60);
    a.label("c2p_ok");
    a.stb(3, kPStr, 2);
    a.li(4, 0);
    a.addi(5, 2, kCStr);
    a.addi(6, 2, static_cast<int16_t>(kPStr + 1));
    a.label("c2p_copy");
    a.cmpw(4, 3);
    a.bge("c2p_emit");
    a.add(7, 5, 4); a.lbz(8, 0, 7);
    a.stbx(8, 6, 4);
    a.addi(4, 4, 1);
    a.b("c2p_copy");
    a.label("c2p_emit");
    a.addi(3, 2, kPStr);
    a.callTVector(impOff(25)); // DrawString
    a.addi(1, 1, 64); a.lwz(0, 8, 1);
    a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); // mtlr r0
    a.blr();

    // =========================================================================
    // draw_ui(): Header + HUD + Phosphor Scope + 16-Band Spectrum + 8-Key Piano
    // =========================================================================
    a.label("draw_ui");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);

    // Background classic light gray
    setRGB(0xE000, 0xE400, 0xE800);
    paintRect(0, 0, kWinW, kWinH);
    setRGB(0xD000, 0xD400, 0xD800);
    paintRect(0, 0, kWinW, 29);
    setRGB(0x7000, 0x7800, 0x8000);
    paintRect(0, 29, kWinW, 30);

    // 4 Waveform selector buttons
    a.li(3, 3); a.callTVector(impOff(23));  // TextFont(geneva)
    a.li(3, 10); a.callTVector(impOff(24)); // TextSize(10)
    static const int16_t kBtnL[4] = {10, 98, 190, 274};
    static const int16_t kBtnR[4] = {92, 184, 268, 364};
    a.lwz(18, kCurWave, 2);
    for (int i = 0; i < 4; ++i) {
        std::string inact = "wb_inact" + std::to_string(i);
        std::string txt   = "wb_txt" + std::to_string(i);
        a.cmpwi(18, static_cast<int16_t>(i));
        a.bne(inact);
        setRGB(0x1000, 0x5800, 0x2800);
        paintRect(kBtnL[i], 5, kBtnR[i], 24);
        setRGB(0xFFFF, 0xFFFF, 0xFFFF);
        a.b(txt);
        a.label(inact);
        setRGB(0xFFFF, 0xFFFF, 0xFFFF);
        paintRect(kBtnL[i], 5, kBtnR[i], 24);
        setRGB(0x2000, 0x2000, 0x2000);
        a.label(txt);
        a.li(3, static_cast<int16_t>(kBtnL[i] + 10)); a.li(4, 18); a.callTVector(impOff(20)); // MoveTo
        a.addi(3, 2, static_cast<int16_t>(kWaveBtnStr + i * 16)); a.callTVector(impOff(25)); // DrawString
        setRGB(0x3000, 0x3800, 0x3800);
        frameRect(kBtnL[i], 5, kBtnR[i], 24);
    }

    // Live HUD: "%s  %.1f Hz  %s"
    a.lwz(19, kCurNote, 2);
    a.addi(3, 2, kCStr);
    a.addi(4, 2, kStrHudFmt);
    a.slwi(5, 19, 2); a.addi(6, 2, kNoteNameC); a.add(5, 6, 5); // note name C* (r5, slot 2)
    a.slwi(6, 19, 3); a.addi(7, 2, kFreqTbl); a.add(6, 7, 6);
    a.lfd(1, 0, 6); // freqHz in f1 (consumes slots 3..4 in PPC varargs ABI)
    a.mulli(8, 18, 12); a.addi(7, 2, kWaveNameC); a.add(8, 7, 8); // wave name C* (r8, slot 5)
    a.callTVector(impOff(38)); // sprintf
    setRGB(0x0C00, 0x3000, 0x1800);
    a.li(3, 382); a.li(4, 18); a.callTVector(impOff(20));
    a.bl("c2p_draw");

    // ---- Phosphor-Green CRT Oscilloscope ----
    setRGB(0x0600, 0x1A00, 0x0C00);
    paintRect(kScopeX, kScopeY, static_cast<int16_t>(kScopeX + kScopeW), static_cast<int16_t>(kScopeY + kScopeH));
    // Grid lines
    setRGB(0x1200, 0x3E00, 0x1E00);
    for (int gx = 1; gx <= 7; ++gx) {
        int16_t x = static_cast<int16_t>(kScopeX + gx * 44);
        a.li(3, x); a.li(4, static_cast<int16_t>(kScopeY + 1)); a.callTVector(impOff(20));
        a.li(3, x); a.li(4, static_cast<int16_t>(kScopeY + kScopeH - 1)); a.callTVector(impOff(21));
    }
    for (int gy = 1; gy <= 3; ++gy) {
        int16_t y = static_cast<int16_t>(kScopeY + gy * 44);
        if (gy == 2) continue;
        a.li(3, static_cast<int16_t>(kScopeX + 1)); a.li(4, y); a.callTVector(impOff(20));
        a.li(3, static_cast<int16_t>(kScopeX + kScopeW - 1)); a.li(4, y); a.callTVector(impOff(21));
    }
    // Brighter center X-axis
    setRGB(0x1E00, 0x6400, 0x2E00);
    a.li(3, static_cast<int16_t>(kScopeX + 1)); a.li(4, 127); a.callTVector(impOff(20));
    a.li(3, static_cast<int16_t>(kScopeX + kScopeW - 1)); a.li(4, 127); a.callTVector(impOff(21));
    // Outer bezel
    setRGB(0x2800, 0x3000, 0x2C00);
    frameRect(kScopeX, kScopeY, static_cast<int16_t>(kScopeX + kScopeW), static_cast<int16_t>(kScopeY + kScopeH));
    // CRT label
    setRGB(0x5A00, 0xDC00, 0x7800);
    a.li(3, static_cast<int16_t>(kScopeX + 8)); a.li(4, static_cast<int16_t>(kScopeY + 15)); a.callTVector(impOff(20));
    a.addi(3, 2, kStrScopeLbl); a.callTVector(impOff(25));

    // Trace pass 0 = soft phosphor bloom (+1px y), pass 1 = bright phosphor core
    a.li(22, 0);
    a.label("sc_pass");
    a.cmpwi(22, 0); a.bne("sc_core_col");
    setRGB(0x1800, 0x8C00, 0x3800);
    a.b("sc_go");
    a.label("sc_core_col");
    setRGB(0x4000, 0xFFFF, 0x6E00);
    a.label("sc_go");
    a.li(16, 0);
    a.label("sc_loop");
    i2d(1, 16, 5);
    a.lfd(0, kScopeCyc, 2);
    a.fmul(1, 1, 0); // phase = i * 2.0 / 340.0
    a.bl("eval_wave");
    a.lfd(0, kScopeAmp, 2);
    a.fneg(0, 0);
    a.lfd(2, kScopeMidY, 2);
    a.fmadd(1, 1, 0, 2); // y = 127 - 66 * wave
    a.fctiwz(1, 1);
    a.stfd(1, kTmpDbl, 2);
    a.lwz(4, static_cast<int16_t>(kTmpDbl + 4), 2);
    a.cmpwi(22, 0); a.bne("sc_noy");
    a.addi(4, 4, 1); // +1px soft bloom on pass 0, exact trace on pass 1
    a.label("sc_noy");
    a.addi(3, 16, static_cast<int16_t>(kScopeX + 8));
    a.cmpwi(16, 0); a.bne("sc_lineto");
    a.callTVector(impOff(20)); // MoveTo
    a.b("sc_next");
    a.label("sc_lineto");
    a.callTVector(impOff(21)); // LineTo
    a.label("sc_next");
    a.addi(16, 16, 1);
    a.cmpwi(16, kScopePts);
    a.blt("sc_loop");
    a.addi(22, 22, 1);
    a.cmpwi(22, 2);
    a.blt("sc_pass");

    // ---- 16-Band Harmonic Spectrum Analyzer ----
    setRGB(0x0600, 0x1600, 0x1000);
    paintRect(kSpecX, kSpecY, static_cast<int16_t>(kSpecX + kSpecW), static_cast<int16_t>(kSpecY + kSpecH));
    setRGB(0x2800, 0x3000, 0x2C00);
    frameRect(kSpecX, kSpecY, static_cast<int16_t>(kSpecX + kSpecW), static_cast<int16_t>(kSpecH + kSpecY));
    setRGB(0x5A00, 0xDC00, 0x7800);
    a.li(3, static_cast<int16_t>(kSpecX + 10)); a.li(4, static_cast<int16_t>(kSpecY + 15)); a.callTVector(impOff(20));
    a.addi(3, 2, kStrSpecLbl); a.callTVector(impOff(25));

    a.li(16, 1); // harmonic k = 1..16
    a.label("hm_bar_loop");
    a.lwz(3, kCurWave, 2);
    a.lfd(1, kZero, 2);
    a.cmpwi(3, 0); a.beq("hb_sine");
    a.cmpwi(3, 1); a.beq("hb_sq");
    a.cmpwi(3, 2); a.beq("hb_saw");
    // Triangle: odd k -> 1/(k*k)
    a.andi_(4, 16, 1); a.cmpwi(4, 0); a.beq("hb_draw");
    i2d(2, 16, 5); a.fmul(2, 2, 2); a.lfd(0, kOne, 2); a.fdiv(1, 0, 2);
    a.b("hb_draw");
    a.label("hb_sine");
    a.cmpwi(16, 1); a.bne("hb_draw");
    a.lfd(1, kOne, 2); a.b("hb_draw");
    a.label("hb_sq");
    a.andi_(4, 16, 1); a.cmpwi(4, 0); a.beq("hb_draw");
    i2d(2, 16, 5); a.lfd(0, kOne, 2); a.fdiv(1, 0, 2); a.b("hb_draw");
    a.label("hb_saw");
    i2d(2, 16, 5); a.lfd(0, kOne, 2); a.fdiv(1, 0, 2);
    a.label("hb_draw");
    a.lfd(0, kBarMaxH, 2);
    a.fmul(1, 1, 0);
    a.fctiwz(1, 1);
    a.stfd(1, kTmpDbl, 2);
    a.lwz(17, static_cast<int16_t>(kTmpDbl + 4), 2); // bar height in pixels (0..134)
    // x0 = kSpecX + 5 + (k - 1) * 10
    a.addi(20, 16, -1);
    a.mulli(20, 20, 10);
    a.addi(20, 20, static_cast<int16_t>(kSpecX + 5));
    // Draw LED segments bottom-up in 4px steps
    a.li(21, 0);
    a.label("hb_seg_loop");
    a.cmpw(21, 17);
    a.bge("hb_next");
    a.cmpwi(21, 104); a.bge("hb_col_hi");
    a.cmpwi(21, 68);  a.bge("hb_col_mid");
    setRGB(0x3000, 0xF000, 0x6000); a.b("hb_seg_go");
    a.label("hb_col_mid");
    setRGB(0xD200, 0xF000, 0x3200); a.b("hb_seg_go");
    a.label("hb_col_hi");
    setRGB(0xFF00, 0x8200, 0x3000);
    a.label("hb_seg_go");
    a.li(0, static_cast<int16_t>(kSpecY + kSpecH - 10));
    a.subf(14, 21, 0); // bot = 206 - segY
    a.addi(15, 14, -3); // top = bot - 3
    a.addi(3, 2, kRect);
    a.mr(4, 20); a.mr(5, 15); a.addi(6, 20, 8); a.mr(7, 14);
    a.callTVector(impOff(14)); // SetRect
    a.addi(3, 2, kRect); a.callTVector(impOff(16)); // PaintRect
    a.addi(21, 21, 5);
    a.b("hb_seg_loop");
    a.label("hb_next");
    a.addi(16, 16, 1);
    a.cmpwi(16, 17);
    a.blt("hm_bar_loop");

    // ---- 8-Key Playable Piano (C4..C5) ----
    a.lwz(19, kCurNote, 2);
    for (int i = 0; i < 8; ++i) {
        int16_t kl = static_cast<int16_t>(kPianoX + i * kKeyW);
        int16_t kr = static_cast<int16_t>(kl + kKeyW);
        std::string nAct = "pk_w" + std::to_string(i);
        std::string nDrw = "pk_d" + std::to_string(i);
        a.cmpwi(19, static_cast<int16_t>(i));
        a.bne(nAct);
        setRGB(0xA500, 0xFA00, 0xB900); // Active mint highlight
        a.b(nDrw);
        a.label(nAct);
        setRGB(0xFFFF, 0xFFFF, 0xFFFF);
        a.label(nDrw);
        paintRect(kl, kPianoY, kr, static_cast<int16_t>(kPianoY + kKeyH));
        setRGB(0x2000, 0x2400, 0x2800);
        frameRect(kl, kPianoY, kr, static_cast<int16_t>(kPianoY + kKeyH));
        // Note name + keyboard shortcut
        a.li(3, static_cast<int16_t>(kl + 25)); a.li(4, static_cast<int16_t>(kPianoY + kKeyH - 26)); a.callTVector(impOff(20));
        a.addi(3, 2, static_cast<int16_t>(kNoteNameStr + i * 4)); a.callTVector(impOff(25));
        setRGB(0x6000, 0x7000, 0x6800);
        a.li(3, static_cast<int16_t>(kl + 29)); a.li(4, static_cast<int16_t>(kPianoY + kKeyH - 10)); a.callTVector(impOff(20));
        a.addi(3, 2, static_cast<int16_t>(kKeyLblStr + i * 4)); a.callTVector(impOff(25));
    }
    // Decorative black keys (between C-D, D-E, F-G, G-A, A-B)
    static const int kBlackIdx[5] = {0, 1, 3, 4, 5};
    setRGB(0x1400, 0x1800, 0x1A00);
    for (int bi : kBlackIdx) {
        int16_t bx = static_cast<int16_t>(kPianoX + (bi + 1) * kKeyW - 19);
        paintRect(bx, kPianoY, static_cast<int16_t>(bx + 38), static_cast<int16_t>(kPianoY + 78));
    }

    // Bottom hint strip
    setRGB(0x3800, 0x4200, 0x3C00);
    a.li(3, 12); a.li(4, 376); a.callTVector(impOff(20));
    a.addi(3, 2, kStrHint); a.callTVector(impOff(25));

    a.addi(1, 1, 64); a.lwz(0, 8, 1);
    a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); // mtlr r0
    a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("Synth & Oscilloscope (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// =============================================================================
// Built-in PowerPC Conway's Life Lab (PPC): 96x64 Toroidal B3/S23 + Age Heatmap
// =============================================================================
bool buildLifePPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    const std::vector<std::pair<const char*, uint8_t>> imps = {
        {"InitGraf",        kPEFTVectorSymbol}, // 0
        {"InitFonts",       kPEFTVectorSymbol}, // 1
        {"InitWindows",     kPEFTVectorSymbol}, // 2
        {"InitMenus",       kPEFTVectorSymbol}, // 3
        {"InitCursor",      kPEFTVectorSymbol}, // 4
        {"NewMenu",         kPEFTVectorSymbol}, // 5
        {"AppendMenu",      kPEFTVectorSymbol}, // 6
        {"InsertMenu",      kPEFTVectorSymbol}, // 7
        {"DrawMenuBar",     kPEFTVectorSymbol}, // 8
        {"MenuSelect",      kPEFTVectorSymbol}, // 9
        {"MenuKey",         kPEFTVectorSymbol}, // 10
        {"HiliteMenu",      kPEFTVectorSymbol}, // 11
        {"NewCWindow",      kPEFTVectorSymbol}, // 12
        {"SetPort",         kPEFTVectorSymbol}, // 13
        {"SetRect",         kPEFTVectorSymbol}, // 14
        {"EraseRect",       kPEFTVectorSymbol}, // 15
        {"PaintRect",       kPEFTVectorSymbol}, // 16
        {"FrameRect",       kPEFTVectorSymbol}, // 17
        {"MoveTo",          kPEFTVectorSymbol}, // 18
        {"LineTo",          kPEFTVectorSymbol}, // 19
        {"RGBForeColor",    kPEFTVectorSymbol}, // 20
        {"TextFont",        kPEFTVectorSymbol}, // 21
        {"TextSize",        kPEFTVectorSymbol}, // 22
        {"DrawString",      kPEFTVectorSymbol}, // 23
        {"WaitNextEvent",   kPEFTVectorSymbol}, // 24
        {"BeginUpdate",     kPEFTVectorSymbol}, // 25
        {"EndUpdate",       kPEFTVectorSymbol}, // 26
        {"FindWindow",      kPEFTVectorSymbol}, // 27
        {"GlobalToLocal",   kPEFTVectorSymbol}, // 28
        {"DragWindow",      kPEFTVectorSymbol}, // 29
        {"TrackGoAway",     kPEFTVectorSymbol}, // 30
        {"ExitToShell",     kPEFTVectorSymbol}, // 31
        {"NewGWorld",       kPEFTVectorSymbol}, // 32
        {"GetGWorldPixMap", kPEFTVectorSymbol}, // 33
        {"GetPixBaseAddr",  kPEFTVectorSymbol}, // 34
        {"CopyBits",        kPEFTVectorSymbol}, // 35
        {"Microseconds",    kPEFTVectorSymbol}, // 36
        {"sprintf",         kPEFTVectorSymbol}, // 37
        {"strlen",          kPEFTVectorSymbol}, // 38
        {"qd",              kPEFDataSymbol},    // 39
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    constexpr int16_t kGridW = 96;
    constexpr int16_t kGridH = 64;
    constexpr int16_t kCells = kGridW * kGridH; // 6144
    constexpr int16_t kGwW   = kGridW * 3;      // 288 (2x2 lit + 1px gap)
    constexpr int16_t kGwH   = kGridH * 3;      // 192
    constexpr int16_t kWinW  = 592;
    constexpr int16_t kWinH  = 436;
    constexpr int16_t kCanX  = 8;
    constexpr int16_t kCanY  = 34;
    constexpr int16_t kCanW  = 576; // 96 * 6
    constexpr int16_t kCanH  = 384; // 64 * 6

    // ---- RTOC Data Layout (imports 8..167, all < 15000) ----
    constexpr int16_t kBiasPos     = 168; // 2^52
    constexpr int16_t kInsnPerGen  = 176; // 307200.0
    constexpr int16_t kCurPreset   = 184; // 0..4
    constexpr int16_t kPaused      = 188; // 0=running, 1=paused
    constexpr int16_t kGen         = 192;
    constexpr int16_t kPop         = 196;
    constexpr int16_t kCurGrid     = 200; // 0=A, 1=B
    constexpr int16_t kRngState    = 204;
    constexpr int16_t kWinPtr      = 208;
    constexpr int16_t kGwPtr       = 212;
    constexpr int16_t kGwRowBytes  = 216;
    constexpr int16_t kGwBase      = 220;
    constexpr int16_t kOutWin      = 224;
    constexpr int16_t kLastMipsDbl = 232;
    constexpr int16_t kUs0         = 240;
    constexpr int16_t kUs1         = 248;
    constexpr int16_t kTmpDbl      = 256;
    constexpr int16_t kEvt         = 264; // 16B
    constexpr int16_t kRect        = 280; // 8B
    constexpr int16_t kSrcRect     = 288; // 8B
    constexpr int16_t kRGB         = 296; // 6B
    constexpr int16_t kPt          = 304; // 4B
    constexpr int16_t kCStr        = 312; // 80B
    constexpr int16_t kPStr        = 392; // 84B

    constexpr int16_t kStrTitle    = 480; // 32B Pascal
    constexpr int16_t kStrApple    = 512;
    constexpr int16_t kStrAppleIt  = 520;
    constexpr int16_t kStrFile     = 552;
    constexpr int16_t kStrFileIt   = 560;
    constexpr int16_t kStrPat      = 576;
    constexpr int16_t kStrPatIt    = 584; // 80B Pascal
    constexpr int16_t kStrSim      = 664;
    constexpr int16_t kStrSimIt    = 672; // 48B Pascal
    constexpr int16_t kStrRule     = 720; // 24B Pascal
    constexpr int16_t kStrHudFmt   = 744; // 64B C
    constexpr int16_t kBtnStr      = 808; // 8 x 12B Pascal (96B)
    constexpr int16_t kPresetNameC = 904; // 5 x 16B C (80B)
    constexpr int16_t kStrRunC     = 984;
    constexpr int16_t kStrPauseC   = 992;
    constexpr int16_t kStrBtnPause = 1000;
    constexpr int16_t kStrBtnRun   = 1008;
    constexpr int16_t kPatGun      = 1024; // pairs (x,y), 0xFF end
    constexpr int16_t kPatPulsar   = 1120;
    constexpr int16_t kPatRPent    = 1248;
    constexpr int16_t kPatAcorn    = 1280;
    constexpr int16_t kColorLUT    = 1312; // 256 * 4 = 1024B -> 2336
    constexpr int16_t kGridA       = 2336; // 6144B -> 8480
    constexpr int16_t kGridB       = 8480; // 6144B -> 14624
    constexpr int16_t kDataSize    = 14632;

    std::vector<uint8_t> data(static_cast<size_t>(kDataSize), 0u);
    auto putBE32 = [&](int16_t off, uint32_t v) {
        data[off]     = static_cast<uint8_t>(v >> 24);
        data[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        data[off + 2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        data[off + 3] = static_cast<uint8_t>(v & 0xFFu);
    };
    auto putF64 = [&](int16_t off, double d) {
        uint64_t u = 0; std::memcpy(&u, &d, 8);
        putBE32(off, static_cast<uint32_t>(u >> 32));
        putBE32(static_cast<int16_t>(off + 4), static_cast<uint32_t>(u & 0xFFFFFFFFu));
    };
    auto putPStr = [&](int16_t off, const std::string& s) {
        data[off] = static_cast<uint8_t>(s.size());
        std::memcpy(data.data() + off + 1, s.data(), s.size());
    };
    auto putCStr = [&](int16_t off, const std::string& s) {
        std::memcpy(data.data() + off, s.data(), s.size());
        data[off + static_cast<int16_t>(s.size())] = 0;
    };
    auto putPairs = [&](int16_t off, const std::vector<std::pair<int, int>>& pts, int ox, int oy) {
        int16_t p = off;
        for (const auto& [x, y] : pts) {
            data[p++] = static_cast<uint8_t>(x + ox);
            data[p++] = static_cast<uint8_t>(y + oy);
        }
        data[p++] = 0xFFu;
        data[p++] = 0xFFu;
    };

    putF64(kBiasPos, 4503599627370496.0);
    putF64(kInsnPerGen, 307200.0);
    putF64(kLastMipsDbl, 0.0);
    putBE32(kCurPreset, 0u);
    putBE32(kPaused, 0u);
    putBE32(kRngState, 0xC0FFEE42u);

    putPStr(kStrTitle,   "Conway's Life Lab (PPC)");
    putPStr(kStrApple,   "\x14");
    putPStr(kStrAppleIt, "About Life (PPC)...");
    putPStr(kStrFile,    "File");
    putPStr(kStrFileIt,  "Quit/Q");
    putPStr(kStrPat,     "Pattern");
    putPStr(kStrPatIt,   "1: Glider Gun/1;2: Pulsar/2;3: R-Pentomino/3;4: Random Soup/4;5: Acorn/5");
    putPStr(kStrSim,     "Sim");
    putPStr(kStrSimIt,   "Pause or Resume/ ;Single Step/S;Clear/C");
    putPStr(kStrRule,    "Rule B3/S23");
    putCStr(kStrHudFmt,  "Gen:%u  Pop:%u  %s  %s  Rule B3/S23  %.0f MIPS");
    static const char* const kBtns[8] = {"1:Gun", "2:Pulsar", "3:R-Pent", "4:Soup", "5:Acorn", "Pause", "Step", "Clear"};
    for (int i = 0; i < 8; ++i) putPStr(static_cast<int16_t>(kBtnStr + i * 12), kBtns[i]);
    static const char* const kPNames[5] = {"Glider Gun", "Pulsar", "R-Pentomino", "Random Soup", "Acorn"};
    for (int i = 0; i < 5; ++i) putCStr(static_cast<int16_t>(kPresetNameC + i * 16), kPNames[i]);
    putCStr(kStrRunC, "RUN");
    putCStr(kStrPauseC, "PAUSE");
    putPStr(kStrBtnPause, "Pause");
    putPStr(kStrBtnRun, "Run");

    // Gosper Glider Gun (36 cells)
    putPairs(kPatGun, {
        {0,4},{0,5},{1,4},{1,5},
        {10,4},{10,5},{10,6},{11,3},{11,7},{12,2},{12,8},{13,2},{13,8},
        {14,5},{15,3},{15,7},{16,4},{16,5},{16,6},{17,5},
        {20,2},{20,3},{20,4},{21,2},{21,3},{21,4},{22,1},{22,5},
        {24,0},{24,1},{24,5},{24,6},
        {34,2},{34,3},{35,2},{35,3}
    }, 8, 8);

    // Pulsar (48 cells, period 3)
    {
        std::vector<std::pair<int, int>> pl;
        static const int kO[3] = {2, 3, 4};
        for (int k : kO) {
            for (int sx : {-1, 1}) {
                for (int sy : {-1, 1}) {
                    pl.push_back({sx * k, sy * 1});
                    pl.push_back({sx * k, sy * 6});
                    pl.push_back({sx * 1, sy * k});
                    pl.push_back({sx * 6, sy * k});
                }
            }
        }
        putPairs(kPatPulsar, pl, 48, 32);
    }
    putPairs(kPatRPent, {{1,0},{2,0},{0,1},{1,1},{1,2}}, 47, 30);
    putPairs(kPatAcorn, {{1,0},{3,1},{0,2},{1,2},{4,2},{5,2},{6,2}}, 44, 30);

    // 256-entry Cell-Age Color Heatmap LUT (0=charcoal dead, 1=spark cyan -> gold -> magenta)
    auto lerpCol = [](uint8_t r0, uint8_t g0, uint8_t b0, uint8_t r1, uint8_t g1, uint8_t b1, float t) -> uint32_t {
        uint8_t r = static_cast<uint8_t>(r0 + (r1 - r0) * t);
        uint8_t g = static_cast<uint8_t>(g0 + (g1 - g0) * t);
        uint8_t b = static_cast<uint8_t>(b0 + (b1 - b0) * t);
        return (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
    };
    putBE32(kColorLUT, 0x0010121Au); // dead cell charcoal
    for (int age = 1; age < 256; ++age) {
        uint32_t c;
        if (age == 1)       c = 0x00A8FFFFu; // brand-new electric white-cyan spark
        else if (age <= 7)  c = lerpCol(0x00, 0xE5, 0xFF, 0x20, 0xE8, 0x90, (age - 2) / 5.0f);
        else if (age <= 19) c = lerpCol(0x60, 0xEA, 0x60, 0xFF, 0xD5, 0x40, (age - 8) / 11.0f);
        else if (age <= 39) c = lerpCol(0xFF, 0xC4, 0x30, 0xFF, 0x52, 0x62, (age - 20) / 19.0f);
        else                c = lerpCol(0xF0, 0x40, 0xD8, 0x98, 0x28, 0xE8, std::min(1.0f, (age - 40) / 60.0f));
        putBE32(static_cast<int16_t>(kColorLUT + age * 4), c);
    }

    PPCAsm a;
    auto lbzx = [&](uint32_t d, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (d << 21) | (ra << 16) | (rb << 11) | (87u << 1)); };
    auto stwx = [&](uint32_t s, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (151u << 1)); };
    auto xor_ = [&](uint32_t ra, uint32_t s, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (316u << 1)); };
    auto mtlr0 = [&]() { a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); };
    auto i2d = [&](uint32_t fd, uint32_t rVal, uint32_t rScr) {
        a.lis(rScr, 0x4330);
        a.stw(rScr, kTmpDbl, 2);
        a.stw(rVal, static_cast<int16_t>(kTmpDbl + 4), 2);
        a.lfd(fd, kTmpDbl, 2);
        a.lfd(0, kBiasPos, 2);
        a.fsub(fd, fd, 0);
    };
    auto setRGB = [&](uint16_t r, uint16_t g, uint16_t b) {
        a.li(0, static_cast<int16_t>(r)); a.sth(0, kRGB, 2);
        a.li(0, static_cast<int16_t>(g)); a.sth(0, static_cast<int16_t>(kRGB + 2), 2);
        a.li(0, static_cast<int16_t>(b)); a.sth(0, static_cast<int16_t>(kRGB + 4), 2);
        a.addi(3, 2, kRGB);
        a.callTVector(impOff(20)); // RGBForeColor
    };
    auto setRect = [&](int16_t l, int16_t t, int16_t r, int16_t b) {
        a.addi(3, 2, kRect); a.li(4, l); a.li(5, t); a.li(6, r); a.li(7, b);
        a.callTVector(impOff(14));
    };
    auto paintRect = [&](int16_t l, int16_t t, int16_t r, int16_t b) {
        setRect(l, t, r, b); a.addi(3, 2, kRect); a.callTVector(impOff(16));
    };
    auto frameRect = [&](int16_t l, int16_t t, int16_t r, int16_t b) {
        setRect(l, t, r, b); a.addi(3, 2, kRect); a.callTVector(impOff(17));
    };

    // =========================================================================
    // main()
    // =========================================================================
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -128, 1);
    a.lwz(3, impOff(39), 2); a.addi(3, 3, 202);
    a.callTVector(impOff(0));  // InitGraf
    a.callTVector(impOff(1));  // InitFonts
    a.callTVector(impOff(2));  // InitWindows
    a.callTVector(impOff(3));  // InitMenus
    a.callTVector(impOff(4));  // InitCursor

    auto addMenu = [&](int16_t id, int16_t titleOff, int16_t itemsOff) {
        a.li(3, id); a.addi(4, 2, titleOff); a.callTVector(impOff(5));
        a.mr(14, 3);
        a.mr(3, 14); a.addi(4, 2, itemsOff); a.callTVector(impOff(6));
        a.mr(3, 14); a.li(4, 0); a.callTVector(impOff(7));
    };
    addMenu(1, kStrApple, kStrAppleIt);
    addMenu(2, kStrFile,  kStrFileIt);
    addMenu(3, kStrPat,   kStrPatIt);
    addMenu(4, kStrSim,   kStrSimIt);
    a.callTVector(impOff(8)); // DrawMenuBar

    // 288 x 192 32-bit xRGB8888 offscreen GWorld
    a.addi(3, 2, kSrcRect); a.li(4, 0); a.li(5, 0); a.li(6, kGwW); a.li(7, kGwH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kGwPtr); a.li(4, 32); a.addi(5, 2, kSrcRect); a.li(6, 0); a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(32)); // NewGWorld
    a.lwz(3, kGwPtr, 2);
    a.callTVector(impOff(33)); // GetGWorldPixMap
    a.mr(14, 3);
    a.lwz(4, 0, 14);
    a.lhz(4, 4, 4);
    a.andi_(4, 4, 0x3FFF);
    a.stw(4, kGwRowBytes, 2);
    a.mr(3, 14);
    a.callTVector(impOff(34)); // GetPixBaseAddr
    a.stw(3, kGwBase, 2);

    // NewCWindow(0, {34,24,470,616}, title, true, 0, -1, true, 0)
    setRect(24, 34, static_cast<int16_t>(24 + kWinW), static_cast<int16_t>(34 + kWinH));
    a.li(3, 0); a.addi(4, 2, kRect); a.addi(5, 2, kStrTitle);
    a.li(6, 1); a.li(7, 0); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(12));
    a.stw(3, kWinPtr, 2);
    a.callTVector(impOff(13));

    a.li(3, 0);
    a.bl("load_preset");
    a.bl("draw_ui");

    // Event loop
    a.label("ev_loop");
    a.li(3, -1); a.addi(4, 2, kEvt); a.li(5, 1); a.li(6, 0);
    a.callTVector(impOff(24)); // WaitNextEvent
    a.cmpwi(3, 0);
    a.beq("ev_idle");

    a.lhz(3, kEvt, 2);
    a.cmpwi(3, 1); a.beq("ev_mousedown");
    a.cmpwi(3, 3); a.beq("ev_keydown");
    a.cmpwi(3, 5); a.beq("ev_keydown");
    a.cmpwi(3, 6); a.beq("ev_update");
    a.b("ev_loop");

    a.label("ev_idle");
    a.lwz(3, kPaused, 2);
    a.cmpwi(3, 0);
    a.bne("ev_loop");
    a.bl("step_life");
    a.bl("draw_grid_and_hud");
    a.b("ev_loop");

    a.label("ev_update");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(25));
    a.bl("draw_ui");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(26));
    a.b("ev_loop");

    a.label("ev_mousedown");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.addi(4, 2, kOutWin);
    a.callTVector(impOff(27));
    a.cmpwi(3, 1); a.beq("md_menu");
    a.cmpwi(3, 3); a.beq("md_content");
    a.cmpwi(3, 4); a.beq("md_drag");
    a.cmpwi(3, 6); a.beq("md_goaway");
    a.b("ev_loop");

    a.label("md_drag");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    setRect(0, 20, 640, 480); a.addi(5, 2, kRect);
    a.callTVector(impOff(29));
    a.b("ev_loop");

    a.label("md_goaway");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(30));
    a.cmpwi(3, 0); a.bne("do_quit");
    a.b("ev_loop");

    a.label("md_menu");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(9));
    a.bl("handle_menu");
    a.b("ev_loop");

    a.label("md_content");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.stw(3, kPt, 2);
    a.addi(3, 2, kPt);
    a.callTVector(impOff(28));
    a.lha(14, kPt, 2);
    a.lha(15, static_cast<int16_t>(kPt + 2), 2);

    a.cmpwi(14, 5); a.blt("md_chk_grid");
    a.cmpwi(14, 24); a.bgt("md_chk_grid");
    static const int16_t kBL[8] = {8, 66, 130, 196, 254, 324, 386, 432};
    static const int16_t kBR[8] = {62, 126, 192, 250, 314, 382, 428, 478};
    for (int i = 0; i < 8; ++i) {
        std::string nxt = "md_nb" + std::to_string(i);
        a.cmpwi(15, kBL[i]); a.blt(nxt);
        a.cmpwi(15, kBR[i]); a.bgt(nxt);
        if (i < 5) {
            a.li(3, static_cast<int16_t>(i));
            a.bl("load_preset");
            a.bl("draw_ui");
        } else if (i == 5) {
            a.bl("toggle_pause");
        } else if (i == 6) {
            a.bl("step_life");
            a.bl("draw_grid_and_hud");
        } else {
            a.bl("clear_grid");
            a.bl("draw_grid_and_hud");
        }
        a.b("ev_loop");
        a.label(nxt);
    }
    a.b("ev_loop");

    a.label("md_chk_grid");
    a.cmpwi(14, kCanY); a.blt("ev_loop");
    a.cmpwi(14, static_cast<int16_t>(kCanY + kCanH)); a.bge("ev_loop");
    a.cmpwi(15, kCanX); a.blt("ev_loop");
    a.cmpwi(15, static_cast<int16_t>(kCanX + kCanW)); a.bge("ev_loop");
    a.addi(15, 15, static_cast<int16_t>(-kCanX));
    a.addi(14, 14, static_cast<int16_t>(-kCanY));
    a.li(4, 6);
    a.divw(15, 15, 4);
    a.divw(14, 14, 4);
    a.mulli(14, 14, kGridW);
    a.add(14, 14, 15);
    a.lwz(3, kCurGrid, 2);
    a.cmpwi(3, 0); a.bne("md_g1");
    a.addi(4, 2, kGridA); a.b("md_gtog");
    a.label("md_g1"); a.addi(4, 2, kGridB);
    a.label("md_gtog");
    lbzx(5, 4, 14);
    a.lwz(6, kPop, 2);
    a.cmpwi(5, 0); a.bne("md_kill");
    a.li(5, 1); a.addi(6, 6, 1); a.b("md_gst");
    a.label("md_kill");
    a.li(5, 0); a.addi(6, 6, -1);
    a.label("md_gst");
    a.stbx(5, 4, 14);
    a.stw(6, kPop, 2);
    a.bl("draw_grid_and_hud");
    a.b("ev_loop");

    a.label("ev_keydown");
    a.lwz(14, static_cast<int16_t>(kEvt + 2), 2);
    a.andi_(14, 14, 0xFF);
    a.lhz(15, static_cast<int16_t>(kEvt + 14), 2);
    a.andi_(15, 15, 0x0100);
    a.cmpwi(15, 0); a.beq("kd_plain");
    a.mr(3, 14); a.callTVector(impOff(10));
    a.bl("handle_menu");
    a.b("ev_loop");

    a.label("kd_plain");
    a.cmpwi(14, 'q'); a.beq("do_quit");
    a.cmpwi(14, 'Q'); a.beq("do_quit");
    a.cmpwi(14, 27);  a.beq("do_quit");
    a.cmpwi(14, ' '); a.beq("kd_pause");
    a.cmpwi(14, 's'); a.beq("kd_step");
    a.cmpwi(14, 'S'); a.beq("kd_step");
    a.cmpwi(14, 'c'); a.beq("kd_clear");
    a.cmpwi(14, 'C'); a.beq("kd_clear");
    for (int i = 0; i < 5; ++i) {
        a.cmpwi(14, static_cast<int16_t>('1' + i));
        a.beq("kd_p" + std::to_string(i));
    }
    a.b("ev_loop");

    a.label("kd_pause"); a.bl("toggle_pause"); a.b("ev_loop");
    a.label("kd_step");  a.bl("step_life"); a.bl("draw_grid_and_hud"); a.b("ev_loop");
    a.label("kd_clear"); a.bl("clear_grid"); a.bl("draw_grid_and_hud"); a.b("ev_loop");
    for (int i = 0; i < 5; ++i) {
        a.label("kd_p" + std::to_string(i));
        a.li(3, static_cast<int16_t>(i));
        a.bl("load_preset");
        a.bl("draw_ui");
        a.b("ev_loop");
    }

    a.label("toggle_pause");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kPaused, 2);
    a.cmpwi(3, 0); a.bne("tp_unpause");
    a.li(3, 1); a.b("tp_store");
    a.label("tp_unpause"); a.li(3, 0);
    a.label("tp_store"); a.stw(3, kPaused, 2);
    a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("handle_menu");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.srwi16(14, 3); a.andi_(15, 3, 0xFFFF);
    a.cmpwi(14, 2); a.bne("hm_pat");
    a.cmpwi(15, 1); a.beq("do_quit");
    a.b("hm_done");
    a.label("hm_pat");
    a.cmpwi(14, 3); a.bne("hm_sim");
    a.cmpwi(15, 1); a.blt("hm_done");
    a.cmpwi(15, 5); a.bgt("hm_done");
    a.addi(3, 15, -1); a.bl("load_preset"); a.bl("draw_ui");
    a.b("hm_done");
    a.label("hm_sim");
    a.cmpwi(14, 4); a.bne("hm_done");
    a.cmpwi(15, 1); a.beq("hms_p");
    a.cmpwi(15, 2); a.beq("hms_s");
    a.cmpwi(15, 3); a.beq("hms_c");
    a.b("hm_done");
    a.label("hms_p"); a.bl("toggle_pause"); a.b("hm_done");
    a.label("hms_s"); a.bl("step_life"); a.bl("draw_grid_and_hud"); a.b("hm_done");
    a.label("hms_c"); a.bl("clear_grid"); a.bl("draw_grid_and_hud");
    a.label("hm_done");
    a.li(3, 0); a.callTVector(impOff(11));
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("do_quit");
    a.callTVector(impOff(31));
    a.addi(1, 1, 128); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // =========================================================================
    // clear_grid()
    // =========================================================================
    a.label("clear_grid");
    a.li(3, 0); a.li(4, 0);
    a.addi(5, 2, kGridA);
    a.addi(6, 2, kGridB);
    a.label("cg_loop");
    a.stbx(4, 5, 3);
    a.stbx(4, 6, 3);
    a.addi(3, 3, 1);
    a.cmpwi(3, kCells);
    a.blt("cg_loop");
    a.stw(4, kGen, 2);
    a.stw(4, kPop, 2);
    a.stw(4, kCurGrid, 2);
    a.blr();

    // =========================================================================
    // load_preset(r3 = 0..4)
    // =========================================================================
    a.label("load_preset");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.stw(3, kCurPreset, 2);
    a.bl("clear_grid");
    a.lwz(3, kCurPreset, 2);
    a.cmpwi(3, 3); a.beq("lp_soup");
    a.cmpwi(3, 0); a.beq("lp_p0");
    a.cmpwi(3, 1); a.beq("lp_p1");
    a.cmpwi(3, 2); a.beq("lp_p2");
    a.addi(4, 2, kPatAcorn); a.b("lp_pairs");
    a.label("lp_p0"); a.addi(4, 2, kPatGun); a.b("lp_pairs");
    a.label("lp_p1"); a.addi(4, 2, kPatPulsar); a.b("lp_pairs");
    a.label("lp_p2"); a.addi(4, 2, kPatRPent);
    a.label("lp_pairs");
    a.addi(5, 2, kGridA);
    a.li(6, 0);
    a.label("lp_loop");
    a.lbz(7, 0, 4);
    a.cmpwi(7, 0xFF); a.beq("lp_done");
    a.lbz(8, 1, 4);
    a.mulli(8, 8, kGridW);
    a.add(8, 8, 7);
    a.li(9, 1);
    a.stbx(9, 5, 8);
    a.addi(6, 6, 1);
    a.addi(4, 4, 2);
    a.b("lp_loop");

    a.label("lp_soup");
    a.addi(5, 2, kGridA);
    a.lwz(7, kRngState, 2);
    a.li(6, 0); a.li(8, 0);
    a.label("lps_loop");
    a.slwi(9, 7, 13); xor_(7, 7, 9);
    a.srwi(9, 7, 17); xor_(7, 7, 9);
    a.slwi(9, 7, 5);  xor_(7, 7, 9);
    a.andi_(9, 7, 3);
    a.cmpwi(9, 0); a.bne("lps_next");
    a.li(9, 1); a.stbx(9, 5, 8); a.addi(6, 6, 1);
    a.label("lps_next");
    a.addi(8, 8, 1);
    a.cmpwi(8, kCells); a.blt("lps_loop");
    a.stw(7, kRngState, 2);

    a.label("lp_done");
    a.stw(6, kPop, 2);
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // =========================================================================
    // step_life(): toroidal B3/S23 with age increment (1..255)
    // =========================================================================
    a.label("step_life");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.addi(3, 2, kUs0); a.callTVector(impOff(36));

    a.lwz(3, kCurGrid, 2);
    a.cmpwi(3, 0); a.bne("sl_b2a");
    a.addi(14, 2, kGridA); a.addi(15, 2, kGridB); a.li(3, 1); a.b("sl_go");
    a.label("sl_b2a");
    a.addi(14, 2, kGridB); a.addi(15, 2, kGridA); a.li(3, 0);
    a.label("sl_go");
    a.stw(3, kCurGrid, 2);
    a.li(18, 0);
    a.li(16, 0);

    a.label("sl_y");
    a.addi(19, 16, -1); a.cmpwi(19, 0); a.bge("sl_ym_ok"); a.li(19, static_cast<int16_t>(kGridH - 1));
    a.label("sl_ym_ok");
    a.addi(21, 16, 1);  a.cmpwi(21, kGridH); a.blt("sl_yp_ok"); a.li(21, 0);
    a.label("sl_yp_ok");
    a.mulli(19, 19, kGridW);
    a.mulli(20, 16, kGridW);
    a.mulli(21, 21, kGridW);

    a.li(17, 0);
    a.label("sl_x");
    a.addi(22, 17, -1); a.cmpwi(22, 0); a.bge("sl_xm_ok"); a.li(22, static_cast<int16_t>(kGridW - 1));
    a.label("sl_xm_ok");
    a.addi(23, 17, 1);  a.cmpwi(23, kGridW); a.blt("sl_xp_ok"); a.li(23, 0);
    a.label("sl_xp_ok");

    a.li(24, 0);
    auto addNb = [&](uint32_t rRow, uint32_t rCol) {
        std::string lbl = "nb_skip_" + std::to_string(a.code.size());
        a.add(3, rRow, rCol); lbzx(4, 14, 3);
        a.cmpwi(4, 0); a.beq(lbl);
        a.addi(24, 24, 1);
        a.label(lbl);
    };
    addNb(19, 22); addNb(19, 17); addNb(19, 23);
    addNb(20, 22);                addNb(20, 23);
    addNb(21, 22); addNb(21, 17); addNb(21, 23);

    a.add(3, 20, 17);
    lbzx(25, 14, 3);
    a.li(4, 0);
    a.cmpwi(25, 0); a.bne("sl_alive");
    a.cmpwi(24, 3); a.bne("sl_write");
    a.li(4, 1); a.addi(18, 18, 1); a.b("sl_write");
    a.label("sl_alive");
    a.cmpwi(24, 2); a.beq("sl_surv");
    a.cmpwi(24, 3); a.bne("sl_write");
    a.label("sl_surv");
    a.addi(4, 25, 1);
    a.cmpwi(4, 255); a.ble("sl_age_ok"); a.li(4, 255);
    a.label("sl_age_ok");
    a.addi(18, 18, 1);
    a.label("sl_write");
    a.stbx(4, 15, 3);

    a.addi(17, 17, 1);
    a.cmpwi(17, kGridW); a.blt("sl_x");
    a.addi(16, 16, 1);
    a.cmpwi(16, kGridH); a.blt("sl_y");

    a.stw(18, kPop, 2);
    a.lwz(3, kGen, 2); a.addi(3, 3, 1); a.stw(3, kGen, 2);

    a.addi(3, 2, kUs1); a.callTVector(impOff(36));
    a.lwz(3, static_cast<int16_t>(kUs0 + 4), 2);
    a.lwz(4, static_cast<int16_t>(kUs1 + 4), 2);
    a.subf(3, 3, 4);
    a.cmpwi(3, 1); a.bge("sl_us_ok"); a.li(3, 1);
    a.label("sl_us_ok");
    i2d(1, 3, 5);
    a.lfd(0, kInsnPerGen, 2);
    a.fdiv(1, 0, 1);
    a.stfd(1, kLastMipsDbl, 2);

    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // =========================================================================
    // draw_grid_and_hud()
    // =========================================================================
    a.label("draw_grid_and_hud");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);

    a.lwz(3, kCurGrid, 2);
    a.cmpwi(3, 0); a.bne("dg_b");
    a.addi(14, 2, kGridA); a.b("dg_go");
    a.label("dg_b"); a.addi(14, 2, kGridB);
    a.label("dg_go");
    a.lwz(15, kGwBase, 2);
    a.lwz(16, kGwRowBytes, 2);
    a.addi(17, 2, kColorLUT);
    a.lis(18, 0x001B); a.ori(18, 18, 0x1F2E);

    a.li(19, 0);
    a.label("dg_y");
    a.mulli(20, 19, 3);
    a.mr(22, 15);
    a.li(3, 0);
    a.cmpwi(20, 0); a.beq("dg_rp_ok");
    a.label("dg_rp_mul");
    a.add(22, 22, 16); a.addi(3, 3, 1); a.cmpw(3, 20); a.blt("dg_rp_mul");
    a.label("dg_rp_ok");
    a.add(23, 22, 16);
    a.add(24, 23, 16);
    a.mulli(21, 19, kGridW);

    a.li(25, 0);
    a.label("dg_x");
    a.add(3, 21, 25);
    lbzx(4, 14, 3);
    a.slwi(4, 4, 2);
    a.lwzx(5, 17, 4);
    a.mulli(6, 25, 12);
    stwx(5, 22, 6);
    stwx(5, 23, 6);
    stwx(18, 24, 6);
    a.addi(7, 6, 4);
    stwx(5, 22, 7);
    stwx(5, 23, 7);
    stwx(18, 24, 7);
    a.addi(7, 6, 8);
    stwx(18, 22, 7);
    stwx(18, 23, 7);
    stwx(18, 24, 7);

    a.addi(25, 25, 1);
    a.cmpwi(25, kGridW); a.blt("dg_x");
    a.addi(19, 19, 1);
    a.cmpwi(19, kGridH); a.blt("dg_y");

    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    setRect(kCanX, kCanY, static_cast<int16_t>(kCanX + kCanW), static_cast<int16_t>(kCanY + kCanH));
    a.lwz(3, kGwPtr, 2); a.addi(3, 3, 2);
    a.lwz(4, kWinPtr, 2); a.addi(4, 4, 2);
    a.addi(5, 2, kSrcRect); a.addi(6, 2, kRect);
    a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(35)); // CopyBits

    setRGB(0x1A00, 0x1E00, 0x2800);
    paintRect(0, 418, kWinW, kWinH);
    a.addi(3, 2, kCStr);
    a.addi(4, 2, kStrHudFmt);
    a.lwz(5, kGen, 2);
    a.lwz(6, kPop, 2);
    a.lwz(7, kCurPreset, 2); a.slwi(7, 7, 4); a.addi(8, 2, kPresetNameC); a.add(7, 8, 7);
    a.lwz(8, kPaused, 2);
    a.cmpwi(8, 0); a.bne("hud_p");
    a.addi(8, 2, kStrRunC); a.b("hud_f");
    a.label("hud_p"); a.addi(8, 2, kStrPauseC);
    a.label("hud_f");
    a.lfd(1, kLastMipsDbl, 2);
    a.callTVector(impOff(37));

    a.addi(3, 2, kCStr); a.callTVector(impOff(38));
    a.cmpwi(3, 76); a.ble("hc_ok"); a.li(3, 76);
    a.label("hc_ok");
    a.stb(3, kPStr, 2);
    a.li(4, 0); a.addi(5, 2, kCStr); a.addi(6, 2, static_cast<int16_t>(kPStr + 1));
    a.label("hc_cp");
    a.cmpw(4, 3); a.bge("hc_dr");
    a.add(7, 5, 4); a.lbz(8, 0, 7); a.stbx(8, 6, 4);
    a.addi(4, 4, 1); a.b("hc_cp");
    a.label("hc_dr");
    a.li(3, 3); a.callTVector(impOff(21));
    a.li(3, 10); a.callTVector(impOff(22));
    setRGB(0xA000, 0xF000, 0xFF00);
    a.li(3, 10); a.li(4, 431); a.callTVector(impOff(18));
    a.addi(3, 2, kPStr); a.callTVector(impOff(23));

    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // =========================================================================
    // draw_ui()
    // =========================================================================
    a.label("draw_ui");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    setRGB(0x2200, 0x2600, 0x3000);
    paintRect(0, 0, kWinW, kWinH);
    a.li(3, 3); a.callTVector(impOff(21));
    a.li(3, 10); a.callTVector(impOff(22));

    a.lwz(18, kCurPreset, 2);
    for (int i = 0; i < 8; ++i) {
        if (i < 5) {
            std::string offLbl = "lb_off" + std::to_string(i);
            std::string txtLbl = "lb_txt" + std::to_string(i);
            a.cmpwi(18, static_cast<int16_t>(i)); a.bne(offLbl);
            setRGB(0x0000, 0xAF00, 0xDC00);
            paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0x0800, 0x1000, 0x1800);
            a.b(txtLbl);
            a.label(offLbl);
            setRGB(0x3600, 0x3D00, 0x4E00);
            paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0xE800, 0xEE00, 0xF800);
            a.label(txtLbl);
            a.li(3, static_cast<int16_t>(kBL[i] + 7)); a.li(4, 18); a.callTVector(impOff(18));
            a.addi(3, 2, static_cast<int16_t>(kBtnStr + i * 12)); a.callTVector(impOff(23));
        } else {
            setRGB(0x3A00, 0x3400, 0x4C00);
            paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0xFF00, 0xE600, 0x9000);
            a.li(3, static_cast<int16_t>(kBL[i] + 8)); a.li(4, 18); a.callTVector(impOff(18));
            if (i == 5) {
                a.lwz(3, kPaused, 2); a.cmpwi(3, 0); a.bne("lb_run");
                a.addi(3, 2, kStrBtnPause); a.b("lb_pdr");
                a.label("lb_run"); a.addi(3, 2, kStrBtnRun);
                a.label("lb_pdr"); a.callTVector(impOff(23));
            } else {
                a.addi(3, 2, static_cast<int16_t>(kBtnStr + i * 12)); a.callTVector(impOff(23));
            }
        }
        setRGB(0x5A00, 0x6600, 0x7E00);
        frameRect(kBL[i], 5, kBR[i], 24);
    }

    setRGB(0x8800, 0xE000, 0xF500);
    a.li(3, 494); a.li(4, 18); a.callTVector(impOff(18));
    a.addi(3, 2, kStrRule); a.callTVector(impOff(23));

    setRGB(0x3800, 0x4200, 0x5800);
    frameRect(static_cast<int16_t>(kCanX - 1), static_cast<int16_t>(kCanY - 1),
              static_cast<int16_t>(kCanX + kCanW + 1), static_cast<int16_t>(kCanY + kCanH + 1));

    a.bl("draw_grid_and_hud");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("Conway's Life Lab (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

// =============================================================================
// Built-in PowerPC 3D Solid Renderer (PPC): FPU Perspective + Backface Cull +
// Painter's Algorithm Flat-Shaded Lambertian/Specular Rim + Wireframe GWorld
// =============================================================================
bool buildCube3DPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc) {
    const std::vector<std::pair<const char*, uint8_t>> imps = {
        {"InitGraf",        kPEFTVectorSymbol}, // 0
        {"InitFonts",       kPEFTVectorSymbol}, // 1
        {"InitWindows",     kPEFTVectorSymbol}, // 2
        {"InitMenus",       kPEFTVectorSymbol}, // 3
        {"InitCursor",      kPEFTVectorSymbol}, // 4
        {"NewMenu",         kPEFTVectorSymbol}, // 5
        {"AppendMenu",      kPEFTVectorSymbol}, // 6
        {"InsertMenu",      kPEFTVectorSymbol}, // 7
        {"DrawMenuBar",     kPEFTVectorSymbol}, // 8
        {"MenuSelect",      kPEFTVectorSymbol}, // 9
        {"MenuKey",         kPEFTVectorSymbol}, // 10
        {"HiliteMenu",      kPEFTVectorSymbol}, // 11
        {"NewCWindow",      kPEFTVectorSymbol}, // 12
        {"SetPort",         kPEFTVectorSymbol}, // 13
        {"SetRect",         kPEFTVectorSymbol}, // 14
        {"EraseRect",       kPEFTVectorSymbol}, // 15
        {"PaintRect",       kPEFTVectorSymbol}, // 16
        {"FrameRect",       kPEFTVectorSymbol}, // 17
        {"MoveTo",          kPEFTVectorSymbol}, // 18
        {"LineTo",          kPEFTVectorSymbol}, // 19
        {"RGBForeColor",    kPEFTVectorSymbol}, // 20
        {"TextFont",        kPEFTVectorSymbol}, // 21
        {"TextSize",        kPEFTVectorSymbol}, // 22
        {"DrawString",      kPEFTVectorSymbol}, // 23
        {"WaitNextEvent",   kPEFTVectorSymbol}, // 24
        {"BeginUpdate",     kPEFTVectorSymbol}, // 25
        {"EndUpdate",       kPEFTVectorSymbol}, // 26
        {"FindWindow",      kPEFTVectorSymbol}, // 27
        {"GlobalToLocal",   kPEFTVectorSymbol}, // 28
        {"DragWindow",      kPEFTVectorSymbol}, // 29
        {"TrackGoAway",     kPEFTVectorSymbol}, // 30
        {"ExitToShell",     kPEFTVectorSymbol}, // 31
        {"NewGWorld",       kPEFTVectorSymbol}, // 32
        {"GetGWorldPixMap", kPEFTVectorSymbol}, // 33
        {"GetPixBaseAddr",  kPEFTVectorSymbol}, // 34
        {"CopyBits",        kPEFTVectorSymbol}, // 35
        {"Microseconds",    kPEFTVectorSymbol}, // 36
        {"sprintf",         kPEFTVectorSymbol}, // 37
        {"strlen",          kPEFTVectorSymbol}, // 38
        {"sin",             kPEFTVectorSymbol}, // 39
        {"cos",             kPEFTVectorSymbol}, // 40
        {"GetMouse",        kPEFTVectorSymbol}, // 41
        {"Button",          kPEFTVectorSymbol}, // 42
        {"qd",              kPEFDataSymbol},    // 43
    };
    auto impOff = [](int idx) -> int16_t { return static_cast<int16_t>(8 + idx * 4); };

    constexpr int16_t kRtW  = 320;
    constexpr int16_t kRtH  = 216;
    constexpr int16_t kWinW = 592;
    constexpr int16_t kWinH = 436;
    constexpr int16_t kCanX = 8;
    constexpr int16_t kCanY = 34;
    constexpr int16_t kCanW = 576;
    constexpr int16_t kCanH = 384;

    // Build all 4 parametric 3D meshes with mathematically guaranteed outward CCW winding!
    struct Vec3 { double x, y, z; };
    struct Tri  { uint16_t a, b, c; uint8_t r, g, bcol; };
    struct MeshData { std::vector<Vec3> verts; std::vector<Tri> tris; };

    auto fixWinding = [](MeshData& m, size_t ti, const Vec3& outDir) {
        Tri& t = m.tris[ti];
        const Vec3& A = m.verts[t.a];
        const Vec3& B = m.verts[t.b];
        const Vec3& C = m.verts[t.c];
        Vec3 e1{B.x - A.x, B.y - A.y, B.z - A.z};
        Vec3 e2{C.x - A.x, C.y - A.y, C.z - A.z};
        Vec3 n{e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x};
        if (n.x * outDir.x + n.y * outDir.y + n.z * outDir.z < 0.0) std::swap(t.b, t.c);
    };
    auto hsvRgb = [](double h, double s, double v, uint8_t& r, uint8_t& g, uint8_t& b) {
        h = std::fmod(std::fmod(h, 1.0) + 1.0, 1.0) * 6.0;
        int i = static_cast<int>(h);
        double f = h - i;
        double p = v * (1.0 - s), q = v * (1.0 - s * f), t = v * (1.0 - s * (1.0 - f));
        double rr = 0, gg = 0, bb = 0;
        switch (i % 6) {
            case 0: rr = v; gg = t; bb = p; break;
            case 1: rr = q; gg = v; bb = p; break;
            case 2: rr = p; gg = v; bb = t; break;
            case 3: rr = p; gg = q; bb = v; break;
            case 4: rr = t; gg = p; bb = v; break;
            default: rr = v; gg = p; bb = q; break;
        }
        r = static_cast<uint8_t>(std::clamp(static_cast<int>(rr * 255.0), 0, 255));
        g = static_cast<uint8_t>(std::clamp(static_cast<int>(gg * 255.0), 0, 255));
        b = static_cast<uint8_t>(std::clamp(static_cast<int>(bb * 255.0), 0, 255));
    };

    std::array<MeshData, 4> meshes;
    // Mesh 0: Cube (8 verts, 12 tris)
    {
        auto& m = meshes[0];
        m.verts = {
            {-0.95,-0.95,-0.95},{ 0.95,-0.95,-0.95},{ 0.95, 0.95,-0.95},{-0.95, 0.95,-0.95},
            {-0.95,-0.95, 0.95},{ 0.95,-0.95, 0.95},{ 0.95, 0.95, 0.95},{-0.95, 0.95, 0.95}
        };
        const uint16_t q[6][4] = {{0,3,2,1},{4,5,6,7},{0,1,5,4},{2,3,7,6},{1,2,6,5},{0,4,7,3}};
        const uint8_t col[6][3] = {{0x20,0xD8,0xFF},{0xFF,0x68,0x58},{0x38,0xE8,0x88},{0xFF,0xCC,0x38},{0xA8,0x78,0xFF},{0xFF,0x70,0xC8}};
        for (int f = 0; f < 6; ++f) {
            m.tris.push_back({q[f][0], q[f][1], q[f][2], col[f][0], col[f][1], col[f][2]});
            m.tris.push_back({q[f][0], q[f][2], q[f][3], col[f][0], col[f][1], col[f][2]});
            Vec3 ctr{0, 0, 0};
            for (int k = 0; k < 4; ++k) {
                ctr.x += m.verts[q[f][k]].x; ctr.y += m.verts[q[f][k]].y; ctr.z += m.verts[q[f][k]].z;
            }
            fixWinding(m, m.tris.size() - 2, ctr);
            fixWinding(m, m.tris.size() - 1, ctr);
        }
    }
    // Mesh 1: Octahedron (6 verts, 8 tris)
    {
        auto& m = meshes[1];
        m.verts = {{1.35,0,0},{-1.35,0,0},{0,1.35,0},{0,-1.35,0},{0,0,1.35},{0,0,-1.35}};
        const uint16_t fs[8][3] = {{2,4,0},{2,0,5},{2,5,1},{2,1,4},{3,0,4},{3,5,0},{3,1,5},{3,4,1}};
        for (int i = 0; i < 8; ++i) {
            uint8_t r, g, b; hsvRgb(0.50 + i * 0.08, 0.78, 0.98, r, g, b);
            m.tris.push_back({fs[i][0], fs[i][1], fs[i][2], r, g, b});
            Vec3 ctr{m.verts[fs[i][0]].x + m.verts[fs[i][1]].x + m.verts[fs[i][2]].x,
                     m.verts[fs[i][0]].y + m.verts[fs[i][1]].y + m.verts[fs[i][2]].y,
                     m.verts[fs[i][0]].z + m.verts[fs[i][1]].z + m.verts[fs[i][2]].z};
            fixWinding(m, m.tris.size() - 1, ctr);
        }
    }
    // Mesh 2: Icosahedron (12 verts, 20 tris)
    {
        auto& m = meshes[2];
        const double phi = (1.0 + std::sqrt(5.0)) * 0.5;
        const double s = 1.25 / std::sqrt(1.0 + phi * phi);
        m.verts = {
            {-s, phi*s, 0},{s, phi*s, 0},{-s,-phi*s, 0},{s,-phi*s, 0},
            {0,-s, phi*s},{0, s, phi*s},{0,-s,-phi*s},{0, s,-phi*s},
            {phi*s, 0,-s},{phi*s, 0, s},{-phi*s, 0,-s},{-phi*s, 0, s}
        };
        const uint16_t fs[20][3] = {
            {0,11,5},{0,5,1},{0,1,7},{0,7,10},{0,10,11},
            {1,5,9},{5,11,4},{11,10,2},{10,7,6},{7,1,8},
            {3,9,4},{3,4,2},{3,2,6},{3,6,8},{3,8,9},
            {4,9,5},{2,4,11},{6,2,10},{8,6,7},{9,8,1}
        };
        for (int i = 0; i < 20; ++i) {
            uint8_t r, g, b; hsvRgb(i / 20.0, 0.72, 0.98, r, g, b);
            m.tris.push_back({fs[i][0], fs[i][1], fs[i][2], r, g, b});
            Vec3 ctr{m.verts[fs[i][0]].x + m.verts[fs[i][1]].x + m.verts[fs[i][2]].x,
                     m.verts[fs[i][0]].y + m.verts[fs[i][1]].y + m.verts[fs[i][2]].y,
                     m.verts[fs[i][0]].z + m.verts[fs[i][1]].z + m.verts[fs[i][2]].z};
            fixWinding(m, m.tris.size() - 1, ctr);
        }
    }
    // Mesh 3: Parametric Torus (14 x 10 = 140 verts, 280 tris)
    {
        auto& m = meshes[3];
        constexpr int kU = 14, kV = 10;
        constexpr double kR = 0.92, kr = 0.38;
        constexpr double k2Pi = 6.28318530717958647692;
        for (int u = 0; u < kU; ++u) {
            double tu = u * k2Pi / kU;
            double cu = std::cos(tu), su = std::sin(tu);
            for (int v = 0; v < kV; ++v) {
                double tv = v * k2Pi / kV;
                double cv = std::cos(tv), sv = std::sin(tv);
                double rr = kR + kr * cv;
                m.verts.push_back({rr * cu, kr * sv, rr * su});
            }
        }
        for (int u = 0; u < kU; ++u) {
            int u1 = (u + 1) % kU;
            double tu = (u + 0.5) * k2Pi / kU;
            Vec3 ringCtr{kR * std::cos(tu), 0.0, kR * std::sin(tu)};
            for (int v = 0; v < kV; ++v) {
                int v1 = (v + 1) % kV;
                uint16_t i00 = static_cast<uint16_t>(u * kV + v);
                uint16_t i10 = static_cast<uint16_t>(u1 * kV + v);
                uint16_t i11 = static_cast<uint16_t>(u1 * kV + v1);
                uint16_t i01 = static_cast<uint16_t>(u * kV + v1);
                uint8_t r, g, b; hsvRgb(static_cast<double>(u) / kU + 0.15 * v / kV, 0.78, 0.98, r, g, b);
                Vec3 mid{(m.verts[i00].x + m.verts[i11].x) * 0.5 - ringCtr.x,
                         (m.verts[i00].y + m.verts[i11].y) * 0.5 - ringCtr.y,
                         (m.verts[i00].z + m.verts[i11].z) * 0.5 - ringCtr.z};
                m.tris.push_back({i00, i10, i11, r, g, b});
                fixWinding(m, m.tris.size() - 1, mid);
                m.tris.push_back({i00, i11, i01, r, g, b});
                fixWinding(m, m.tris.size() - 1, mid);
            }
        }
    }

    // ---- RTOC Data Layout (all offsets < 21000, safe for int16_t displacement!) ----
    constexpr int16_t kBiasPos      = 184;
    constexpr int16_t kBiasSigned   = 192;
    constexpr int16_t kZero         = 200;
    constexpr int16_t kOne          = 208;
    constexpr int16_t kHalf         = 216;
    constexpr int16_t k255          = 224;
    constexpr int16_t kFov          = 232;
    constexpr int16_t kCx           = 240;
    constexpr int16_t kCy           = 248;
    constexpr int16_t kCamDist      = 256;
    constexpr int16_t kMinDist      = 264;
    constexpr int16_t kMaxDist      = 272;
    constexpr int16_t kDistStep     = 280;
    constexpr int16_t kYaw          = 288;
    constexpr int16_t kPitch        = 296;
    constexpr int16_t kYawStep      = 304;
    constexpr int16_t kPitchStep    = 312;
    constexpr int16_t kDragScale    = 320;
    constexpr int16_t kAmb          = 328;
    constexpr int16_t kDiffW        = 336;
    constexpr int16_t kSpecW        = 344;
    constexpr int16_t kLx           = 352;
    constexpr int16_t kLy           = 360;
    constexpr int16_t kLz           = 368;
    constexpr int16_t kEps          = 376;
    constexpr int16_t kInsnPerFrame = 384;
    constexpr int16_t kLastMips     = 392;
    constexpr int16_t kCosY         = 400;
    constexpr int16_t kSinY         = 408;
    constexpr int16_t kCosX         = 416;
    constexpr int16_t kSinX         = 424;
    constexpr int16_t kUs0          = 432;
    constexpr int16_t kUs1          = 440;
    constexpr int16_t kTmpDbl       = 448;
    constexpr int16_t kThree        = 456;

    constexpr int16_t kCurMesh      = 464;
    constexpr int16_t kWireMode     = 468;
    constexpr int16_t kAutoSpin     = 472;
    constexpr int16_t kVisCount     = 476;
    constexpr int16_t kTotTris      = 480;
    constexpr int16_t kWinPtr       = 484;
    constexpr int16_t kGwPtr        = 488;
    constexpr int16_t kGwRowBytes   = 492;
    constexpr int16_t kGwBase       = 496;
    constexpr int16_t kOutWin       = 500;
    constexpr int16_t kEvt          = 504; // 16B
    constexpr int16_t kRect         = 520; // 8B
    constexpr int16_t kSrcRect      = 528; // 8B
    constexpr int16_t kRGB          = 536; // 6B
    constexpr int16_t kPt           = 544; // 4B
    constexpr int16_t kPrevPt       = 548; // 4B
    constexpr int16_t kCStr         = 552; // 80B
    constexpr int16_t kPStr         = 632; // 84B

    constexpr int16_t kStrTitle     = 720; // 32B
    constexpr int16_t kStrApple     = 752;
    constexpr int16_t kStrAppleIt   = 760;
    constexpr int16_t kStrFile      = 792;
    constexpr int16_t kStrFileIt    = 800;
    constexpr int16_t kStrMesh      = 816;
    constexpr int16_t kStrMeshIt    = 824; // 64B
    constexpr int16_t kStrView      = 888;
    constexpr int16_t kStrViewIt    = 896; // 64B
    constexpr int16_t kStrHudFmt    = 960; // 64B C
    constexpr int16_t kBtnStr       = 1024; // 8 x 12B Pascal (96B)
    constexpr int16_t kMeshNameC    = 1120; // 4 x 16B C (64B)
    constexpr int16_t kStrShadedC   = 1184;
    constexpr int16_t kStrWireC     = 1192;
    constexpr int16_t kStrBtnWire   = 1200;
    constexpr int16_t kStrBtnShade  = 1212;
    constexpr int16_t kStrBtnSpin   = 1224;
    constexpr int16_t kStrBtnHold   = 1236;
    constexpr int16_t kMeshDesc     = 1248; // 4 x 16B (vertOff, triOff, nVerts, nTris)
    constexpr int16_t kVertsBase    = 1312; // 166 * 24B = 3984B -> 5296
    constexpr int16_t kTrisBase     = 5296; // 320 * 12B = 3840B -> 9136 (a,b,c u16 + pad u16 + r,g,b,0)
    constexpr int16_t kXformBase    = 9136; // 140 * 40B = 5600B -> 14736 (rx,ry,rz,sx,sy doubles)
    constexpr int16_t kVisBase      = 14736; // 280 * 16B = 4480B -> 19216 (avgZ dbl@0, rgb u32@8, triIdx u32@12)
    constexpr int16_t kDataSize     = 19232;

    std::vector<uint8_t> data(static_cast<size_t>(kDataSize), 0u);
    auto putBE16 = [&](int16_t off, uint16_t v) {
        data[off]     = static_cast<uint8_t>(v >> 8);
        data[off + 1] = static_cast<uint8_t>(v & 0xFFu);
    };
    auto putBE32 = [&](int16_t off, uint32_t v) {
        data[off]     = static_cast<uint8_t>(v >> 24);
        data[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        data[off + 2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        data[off + 3] = static_cast<uint8_t>(v & 0xFFu);
    };
    auto putF64 = [&](int16_t off, double d) {
        uint64_t u = 0; std::memcpy(&u, &d, 8);
        putBE32(off, static_cast<uint32_t>(u >> 32));
        putBE32(static_cast<int16_t>(off + 4), static_cast<uint32_t>(u & 0xFFFFFFFFu));
    };
    auto putPStr = [&](int16_t off, const std::string& s) {
        data[off] = static_cast<uint8_t>(s.size());
        std::memcpy(data.data() + off + 1, s.data(), s.size());
    };
    auto putCStr = [&](int16_t off, const std::string& s) {
        std::memcpy(data.data() + off, s.data(), s.size());
        data[off + static_cast<int16_t>(s.size())] = 0;
    };

    putF64(kBiasPos,      4503599627370496.0);
    putF64(kBiasSigned,   4503601774854144.0);
    putF64(kZero,         0.0);
    putF64(kOne,          1.0);
    putF64(kHalf,         0.5);
    putF64(kThree,        3.0);
    putF64(k255,          255.0);
    putF64(kFov,          270.0);
    putF64(kCx,           160.0);
    putF64(kCy,           108.0);
    putF64(kCamDist,      3.7);
    putF64(kMinDist,      2.2);
    putF64(kMaxDist,      7.5);
    putF64(kDistStep,     0.35);
    putF64(kYaw,          0.55);
    putF64(kPitch,        0.62); // dramatic 3/4 view showing Torus hole & full shaded ring!
    putF64(kYawStep,      0.045);
    putF64(kPitchStep,    0.018);
    putF64(kDragScale,    0.014);
    putF64(kAmb,          0.22);
    putF64(kDiffW,        0.78);
    putF64(kSpecW,        0.52);
    putF64(kLx,          -0.45);
    putF64(kLy,           0.72);
    putF64(kLz,          -0.53);
    putF64(kEps,          1e-6);
    putF64(kInsnPerFrame, 420000.0);
    putF64(kLastMips,     0.0);

    putBE32(kCurMesh,  3u); // Start on Torus!
    putBE32(kWireMode, 0u); // Flat-shaded Lambertian + specular rim
    putBE32(kAutoSpin, 1u); // Auto-spin ON

    putPStr(kStrTitle,    "3D Solid Renderer (PPC)");
    putPStr(kStrApple,    "\x14");
    putPStr(kStrAppleIt,  "About 3D Solid (PPC)...");
    putPStr(kStrFile,     "File");
    putPStr(kStrFileIt,   "Quit/Q");
    putPStr(kStrMesh,     "Mesh");
    putPStr(kStrMeshIt,   "1: Cube/1;2: Octahedron/2;3: Icosahedron/3;4: Torus/4");
    putPStr(kStrView,     "View");
    putPStr(kStrViewIt,   "Wireframe/W;Auto-Spin/ ;Zoom In/+;Zoom Out/-");
    putCStr(kStrHudFmt,   "Mesh: %s  Faces: %u/%u  %s  %.0f MIPS");
    static const char* const kBtns[8] = {"1:Cube", "2:Octa", "3:Icosa", "4:Torus", "Wire", "Hold", "-", "+"};
    for (int i = 0; i < 8; ++i) putPStr(static_cast<int16_t>(kBtnStr + i * 12), kBtns[i]);
    static const char* const kMNames[4] = {"Cube", "Octahedron", "Icosahedron", "Torus"};
    for (int i = 0; i < 4; ++i) putCStr(static_cast<int16_t>(kMeshNameC + i * 16), kMNames[i]);
    putCStr(kStrShadedC, "SHADED");
    putCStr(kStrWireC,   "WIRE");
    putPStr(kStrBtnWire,  "Wire");
    putPStr(kStrBtnShade, "Shade");
    putPStr(kStrBtnSpin,  "Spin");
    putPStr(kStrBtnHold,  "Hold");

    // Pack meshes
    int16_t vCursor = kVertsBase, tCursor = kTrisBase;
    for (int mi = 0; mi < 4; ++mi) {
        putBE32(static_cast<int16_t>(kMeshDesc + mi * 16 + 0), static_cast<uint32_t>(vCursor));
        putBE32(static_cast<int16_t>(kMeshDesc + mi * 16 + 4), static_cast<uint32_t>(tCursor));
        putBE32(static_cast<int16_t>(kMeshDesc + mi * 16 + 8), static_cast<uint32_t>(meshes[mi].verts.size()));
        putBE32(static_cast<int16_t>(kMeshDesc + mi * 16 + 12), static_cast<uint32_t>(meshes[mi].tris.size()));
        for (const auto& v : meshes[mi].verts) {
            putF64(vCursor, v.x); putF64(static_cast<int16_t>(vCursor + 8), v.y);
            putF64(static_cast<int16_t>(vCursor + 16), v.z);
            vCursor = static_cast<int16_t>(vCursor + 24);
        }
        for (const auto& t : meshes[mi].tris) {
            putBE16(tCursor, t.a);
            putBE16(static_cast<int16_t>(tCursor + 2), t.b);
            putBE16(static_cast<int16_t>(tCursor + 4), t.c);
            putBE16(static_cast<int16_t>(tCursor + 6), 0);
            data[tCursor + 8]  = t.r;
            data[tCursor + 9]  = t.g;
            data[tCursor + 10] = t.bcol;
            data[tCursor + 11] = 0;
            tCursor = static_cast<int16_t>(tCursor + 12);
        }
    }

    PPCAsm a;
    auto stwx  = [&](uint32_t s, uint32_t ra, uint32_t rb) { a.emit((31u << 26) | (s << 21) | (ra << 16) | (rb << 11) | (151u << 1)); };
    auto fabs_ = [&](uint32_t d, uint32_t b) { a.emit((63u << 26) | (d << 21) | (b << 11) | (264u << 1)); };
    auto mtlr0 = [&]() { a.emit((31u << 26) | (0u << 21) | (8u << 16) | (467u << 1)); };
    auto i2dS  = [&](uint32_t fd, uint32_t rVal, uint32_t rScr) {
        a.lis(rScr, 0x4330); a.stw(rScr, kTmpDbl, 2);
        a.xoris(rScr, rVal, 0x8000); a.stw(rScr, static_cast<int16_t>(kTmpDbl + 4), 2);
        a.lfd(fd, kTmpDbl, 2); a.lfd(0, kBiasSigned, 2); a.fsub(fd, fd, 0);
    };
    auto i2dP = [&](uint32_t fd, uint32_t rVal, uint32_t rScr) {
        a.lis(rScr, 0x4330); a.stw(rScr, kTmpDbl, 2);
        a.stw(rVal, static_cast<int16_t>(kTmpDbl + 4), 2);
        a.lfd(fd, kTmpDbl, 2); a.lfd(0, kBiasPos, 2); a.fsub(fd, fd, 0);
    };
    auto d2i = [&](uint32_t rDst, uint32_t fSrc) {
        a.fctiwz(0, fSrc); a.stfd(0, kTmpDbl, 2);
        a.lwz(rDst, static_cast<int16_t>(kTmpDbl + 4), 2);
    };
    auto setRGB = [&](uint16_t r, uint16_t g, uint16_t b) {
        a.li(0, static_cast<int16_t>(r)); a.sth(0, kRGB, 2);
        a.li(0, static_cast<int16_t>(g)); a.sth(0, static_cast<int16_t>(kRGB + 2), 2);
        a.li(0, static_cast<int16_t>(b)); a.sth(0, static_cast<int16_t>(kRGB + 4), 2);
        a.addi(3, 2, kRGB); a.callTVector(impOff(20));
    };
    auto setRect = [&](int16_t l, int16_t t, int16_t r, int16_t b) {
        a.addi(3, 2, kRect); a.li(4, l); a.li(5, t); a.li(6, r); a.li(7, b);
        a.callTVector(impOff(14));
    };
    auto paintRect = [&](int16_t l, int16_t t, int16_t r, int16_t b) {
        setRect(l, t, r, b); a.addi(3, 2, kRect); a.callTVector(impOff(16));
    };
    auto frameRect = [&](int16_t l, int16_t t, int16_t r, int16_t b) {
        setRect(l, t, r, b); a.addi(3, 2, kRect); a.callTVector(impOff(17));
    };

    // =========================================================================
    // main()
    // =========================================================================
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -128, 1);
    a.lwz(3, impOff(43), 2); a.addi(3, 3, 202);
    a.callTVector(impOff(0)); a.callTVector(impOff(1)); a.callTVector(impOff(2));
    a.callTVector(impOff(3)); a.callTVector(impOff(4));

    auto addMenu = [&](int16_t id, int16_t titleOff, int16_t itemsOff) {
        a.li(3, id); a.addi(4, 2, titleOff); a.callTVector(impOff(5));
        a.mr(14, 3);
        a.mr(3, 14); a.addi(4, 2, itemsOff); a.callTVector(impOff(6));
        a.mr(3, 14); a.li(4, 0); a.callTVector(impOff(7));
    };
    addMenu(1, kStrApple, kStrAppleIt);
    addMenu(2, kStrFile,  kStrFileIt);
    addMenu(3, kStrMesh,  kStrMeshIt);
    addMenu(4, kStrView,  kStrViewIt);
    a.callTVector(impOff(8));

    // 320 x 216 32-bit GWorld
    a.addi(3, 2, kSrcRect); a.li(4, 0); a.li(5, 0); a.li(6, kRtW); a.li(7, kRtH);
    a.callTVector(impOff(14));
    a.addi(3, 2, kGwPtr); a.li(4, 32); a.addi(5, 2, kSrcRect); a.li(6, 0); a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(32));
    a.lwz(3, kGwPtr, 2); a.callTVector(impOff(33)); a.mr(14, 3);
    a.lwz(4, 0, 14); a.lhz(4, 4, 4); a.andi_(4, 4, 0x3FFF); a.stw(4, kGwRowBytes, 2);
    a.mr(3, 14); a.callTVector(impOff(34)); a.stw(3, kGwBase, 2);

    setRect(24, 34, static_cast<int16_t>(24 + kWinW), static_cast<int16_t>(34 + kWinH));
    a.li(3, 0); a.addi(4, 2, kRect); a.addi(5, 2, kStrTitle);
    a.li(6, 1); a.li(7, 0); a.li(8, -1); a.li(9, 1); a.li(10, 0);
    a.callTVector(impOff(12));
    a.stw(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.bl("draw_ui");

    // Event loop
    a.label("ev_loop");
    a.li(3, -1); a.addi(4, 2, kEvt); a.li(5, 1); a.li(6, 0);
    a.callTVector(impOff(24));
    a.cmpwi(3, 0); a.beq("ev_idle");
    a.lhz(3, kEvt, 2);
    a.cmpwi(3, 1); a.beq("ev_mousedown");
    a.cmpwi(3, 3); a.beq("ev_keydown");
    a.cmpwi(3, 5); a.beq("ev_keydown");
    a.cmpwi(3, 6); a.beq("ev_update");
    a.b("ev_loop");

    a.label("ev_idle");
    a.lwz(3, kAutoSpin, 2); a.cmpwi(3, 0); a.beq("ev_loop");
    a.lfd(1, kYaw, 2); a.lfd(0, kYawStep, 2); a.fadd(1, 1, 0); a.stfd(1, kYaw, 2);
    a.bl("render_3d_and_hud");
    a.b("ev_loop");

    a.label("ev_update");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(25));
    a.bl("draw_ui");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(26));
    a.b("ev_loop");

    a.label("ev_mousedown");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.addi(4, 2, kOutWin); a.callTVector(impOff(27));
    a.cmpwi(3, 1); a.beq("md_menu");
    a.cmpwi(3, 3); a.beq("md_content");
    a.cmpwi(3, 4); a.beq("md_drag");
    a.cmpwi(3, 6); a.beq("md_goaway");
    a.b("ev_loop");

    a.label("md_drag");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    setRect(0, 20, 640, 480); a.addi(5, 2, kRect); a.callTVector(impOff(29));
    a.b("ev_loop");

    a.label("md_goaway");
    a.lwz(3, kOutWin, 2); a.lwz(4, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(30)); a.cmpwi(3, 0); a.bne("do_quit");
    a.b("ev_loop");

    a.label("md_menu");
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.callTVector(impOff(9)); a.bl("handle_menu");
    a.b("ev_loop");

    a.label("md_content");
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    a.lwz(3, static_cast<int16_t>(kEvt + 10), 2);
    a.stw(3, kPt, 2); a.addi(3, 2, kPt); a.callTVector(impOff(28));
    a.lha(14, kPt, 2);
    a.lha(15, static_cast<int16_t>(kPt + 2), 2);
    static const int16_t kBL[8] = {8, 70, 128, 194, 260, 320, 380, 412};
    static const int16_t kBR[8] = {66, 124, 190, 254, 316, 376, 408, 440};
    a.cmpwi(14, 5); a.blt("md_trackball");
    a.cmpwi(14, 24); a.bgt("md_trackball");
    for (int i = 0; i < 8; ++i) {
        std::string nxt = "c3_nb" + std::to_string(i);
        a.cmpwi(15, kBL[i]); a.blt(nxt);
        a.cmpwi(15, kBR[i]); a.bgt(nxt);
        if (i < 4) { a.li(3, static_cast<int16_t>(i)); a.stw(3, kCurMesh, 2); a.bl("draw_ui"); }
        else if (i == 4) { a.bl("toggle_wire"); }
        else if (i == 5) { a.bl("toggle_spin"); }
        else if (i == 6) { a.bl("zoom_out"); }
        else             { a.bl("zoom_in"); }
        a.b("ev_loop");
        a.label(nxt);
    }
    a.b("ev_loop");

    // Live click-drag 3D trackball rotation
    a.label("md_trackball");
    a.lwz(3, kPt, 2); a.stw(3, kPrevPt, 2);
    a.label("tb_loop");
    a.callTVector(impOff(42)); // Button()
    a.cmpwi(3, 0); a.beq("ev_loop");
    a.addi(3, 2, kPt); a.callTVector(impOff(41)); // GetMouse(&pt)
    a.lha(14, kPt, 2); a.lha(15, static_cast<int16_t>(kPt + 2), 2);
    a.lha(16, kPrevPt, 2); a.lha(17, static_cast<int16_t>(kPrevPt + 2), 2);
    a.subf(18, 17, 15); // dx
    a.subf(19, 16, 14); // dy
    a.cmpwi(18, 0); a.bne("tb_upd");
    a.cmpwi(19, 0); a.beq("tb_loop");
    a.label("tb_upd");
    a.lwz(3, kPt, 2); a.stw(3, kPrevPt, 2);
    i2dS(1, 18, 5); a.lfd(0, kDragScale, 2); a.lfd(2, kYaw, 2); a.fmadd(2, 1, 0, 2); a.stfd(2, kYaw, 2);
    i2dS(1, 19, 5); a.lfd(0, kDragScale, 2); a.lfd(2, kPitch, 2); a.fmadd(2, 1, 0, 2); a.stfd(2, kPitch, 2);
    a.bl("render_3d_and_hud");
    a.b("tb_loop");

    a.label("ev_keydown");
    a.lwz(14, static_cast<int16_t>(kEvt + 2), 2); a.andi_(14, 14, 0xFF);
    a.lhz(15, static_cast<int16_t>(kEvt + 14), 2); a.andi_(15, 15, 0x0100);
    a.cmpwi(15, 0); a.beq("kd_plain");
    a.mr(3, 14); a.callTVector(impOff(10)); a.bl("handle_menu"); a.b("ev_loop");

    a.label("kd_plain");
    a.cmpwi(14, 'q'); a.beq("do_quit");
    a.cmpwi(14, 'Q'); a.beq("do_quit");
    a.cmpwi(14, 27);  a.beq("do_quit");
    a.cmpwi(14, 'w'); a.beq("kd_wire");
    a.cmpwi(14, 'W'); a.beq("kd_wire");
    a.cmpwi(14, ' '); a.beq("kd_spin");
    a.cmpwi(14, '+'); a.beq("kd_zin");
    a.cmpwi(14, '='); a.beq("kd_zin");
    a.cmpwi(14, '-'); a.beq("kd_zout");
    for (int i = 0; i < 4; ++i) {
        a.cmpwi(14, static_cast<int16_t>('1' + i)); a.beq("kd_m" + std::to_string(i));
    }
    a.b("ev_loop");
    a.label("kd_wire"); a.bl("toggle_wire"); a.b("ev_loop");
    a.label("kd_spin"); a.bl("toggle_spin"); a.b("ev_loop");
    a.label("kd_zin");  a.bl("zoom_in"); a.b("ev_loop");
    a.label("kd_zout"); a.bl("zoom_out"); a.b("ev_loop");
    for (int i = 0; i < 4; ++i) {
        a.label("kd_m" + std::to_string(i));
        a.li(3, static_cast<int16_t>(i)); a.stw(3, kCurMesh, 2); a.bl("draw_ui"); a.b("ev_loop");
    }

    a.label("toggle_wire");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kWireMode, 2); a.cmpwi(3, 0); a.bne("tw0"); a.li(3, 1); a.b("tws");
    a.label("tw0"); a.li(3, 0);
    a.label("tws"); a.stw(3, kWireMode, 2); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("toggle_spin");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lwz(3, kAutoSpin, 2); a.cmpwi(3, 0); a.bne("ts0"); a.li(3, 1); a.b("tss");
    a.label("ts0"); a.li(3, 0);
    a.label("tss"); a.stw(3, kAutoSpin, 2); a.bl("draw_ui");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("zoom_in");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lfd(1, kCamDist, 2); a.lfd(0, kDistStep, 2); a.fsub(1, 1, 0);
    a.lfd(0, kMinDist, 2); a.fcmpu(0, 1, 0); a.bge("zi_ok"); a.fmr(1, 0);
    a.label("zi_ok"); a.stfd(1, kCamDist, 2); a.bl("render_3d_and_hud");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("zoom_out");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.lfd(1, kCamDist, 2); a.lfd(0, kDistStep, 2); a.fadd(1, 1, 0);
    a.lfd(0, kMaxDist, 2); a.fcmpu(0, 1, 0); a.ble("zo_ok"); a.fmr(1, 0);
    a.label("zo_ok"); a.stfd(1, kCamDist, 2); a.bl("render_3d_and_hud");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("handle_menu");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.srwi16(14, 3); a.andi_(15, 3, 0xFFFF);
    a.cmpwi(14, 2); a.bne("hm_m"); a.cmpwi(15, 1); a.beq("do_quit"); a.b("hm_d");
    a.label("hm_m"); a.cmpwi(14, 3); a.bne("hm_v");
    a.cmpwi(15, 1); a.blt("hm_d"); a.cmpwi(15, 4); a.bgt("hm_d");
    a.addi(3, 15, -1); a.stw(3, kCurMesh, 2); a.bl("draw_ui"); a.b("hm_d");
    a.label("hm_v"); a.cmpwi(14, 4); a.bne("hm_d");
    a.cmpwi(15, 1); a.beq("hmv_w"); a.cmpwi(15, 2); a.beq("hmv_s");
    a.cmpwi(15, 3); a.beq("hmv_i"); a.cmpwi(15, 4); a.beq("hmv_o"); a.b("hm_d");
    a.label("hmv_w"); a.bl("toggle_wire"); a.b("hm_d");
    a.label("hmv_s"); a.bl("toggle_spin"); a.b("hm_d");
    a.label("hmv_i"); a.bl("zoom_in"); a.b("hm_d");
    a.label("hmv_o"); a.bl("zoom_out");
    a.label("hm_d"); a.li(3, 0); a.callTVector(impOff(11));
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    a.label("do_quit");
    a.callTVector(impOff(31));
    a.addi(1, 1, 128); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // =========================================================================
    // render_3d_and_hud()
    // =========================================================================
    a.label("render_3d_and_hud");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    a.addi(3, 2, kUs0); a.callTVector(impOff(36));

    // Clear 320x216 GWorld to clean deep midnight-blue backdrop (zero 8-bit CLUT banding)
    a.lwz(14, kGwBase, 2);
    a.lwz(15, kGwRowBytes, 2);
    a.lis(5, 0x000A); a.ori(5, 5, 0x1028);
    a.li(16, 0);
    a.label("cl_y");
    a.li(17, 0);
    a.label("cl_x");
    a.slwi(6, 17, 2);
    stwx(5, 14, 6);
    a.addi(17, 17, 1); a.cmpwi(17, kRtW); a.blt("cl_x");
    a.add(14, 14, 15);
    a.addi(16, 16, 1); a.cmpwi(16, kRtH); a.blt("cl_y");

    // Precompute sin/cos(yaw), sin/cos(pitch) via MathLib
    a.lfd(1, kYaw, 2); a.callTVector(impOff(40)); a.stfd(1, kCosY, 2);
    a.lfd(1, kYaw, 2); a.callTVector(impOff(39)); a.stfd(1, kSinY, 2);
    a.lfd(1, kPitch, 2); a.callTVector(impOff(40)); a.stfd(1, kCosX, 2);
    a.lfd(1, kPitch, 2); a.callTVector(impOff(39)); a.stfd(1, kSinX, 2);

    // Load active mesh descriptor
    a.lwz(3, kCurMesh, 2); a.slwi(3, 3, 4); a.addi(4, 2, kMeshDesc); a.add(4, 4, 3);
    a.lwz(14, 0, 4); a.add(14, 2, 14); // verts ptr
    a.lwz(15, 4, 4); a.add(15, 2, 15); // tris ptr
    a.lwz(16, 8, 4);                   // nVerts
    a.lwz(17, 12, 4);                  // nTris
    a.stw(17, kTotTris, 2);

    // Transform & perspective-project all vertices into kXformBase (stride 40: rx,ry,rz,sx,sy)
    a.lfd(14, kCosY, 2); a.lfd(15, kSinY, 2); a.lfd(16, kCosX, 2); a.lfd(17, kSinX, 2);
    a.lfd(18, kCamDist, 2); a.lfd(19, kFov, 2); a.lfd(20, kCx, 2); a.lfd(21, kCy, 2);
    a.addi(18, 2, kXformBase);
    a.li(19, 0);
    a.label("xf_loop");
    a.lfd(1, 0, 14); a.lfd(2, 8, 14); a.lfd(3, 16, 14); // vx, vy, vz
    a.fmul(4, 1, 14); a.fmadd(4, 3, 15, 4);             // x1 = vx*cy + vz*sy
    a.fmul(5, 3, 14); a.fnmsub(5, 1, 15, 5);            // z1 = vz*cy - vx*sy
    a.fmul(6, 2, 16); a.fnmsub(6, 5, 17, 6);            // y2 = vy*cx - z1*sx
    a.fmul(7, 5, 16); a.fmadd(7, 2, 17, 7);             // z2 = z1*cx + vy*sx
    a.stfd(4, 0, 18); a.stfd(6, 8, 18); a.stfd(7, 16, 18);
    a.fadd(8, 7, 18); a.fdiv(8, 19, 8);                 // scale = fov / (z2 + camDist)
    a.fmadd(9, 4, 8, 20);                               // sx = cx + x1*scale
    a.fnmsub(10, 6, 8, 21);                             // sy = cy - y2*scale
    a.stfd(9, 24, 18); a.stfd(10, 32, 18);
    a.addi(14, 14, 24); a.addi(18, 18, 40);
    a.addi(19, 19, 1); a.cmpw(19, 16); a.blt("xf_loop");

    // Build visible face list: backface cull + Lambertian diffuse + Fresnel specular rim
    a.li(20, 0); // visCount
    a.addi(21, 2, kVisBase);
    a.addi(22, 2, kXformBase);
    a.li(23, 0); // ti
    a.label("fc_loop");
    a.lhz(3, 0, 15); a.lhz(4, 2, 15); a.lhz(5, 4, 15);
    a.mulli(3, 3, 40); a.add(3, 22, 3); // ptr A
    a.mulli(4, 4, 40); a.add(4, 22, 4); // ptr B
    a.mulli(5, 5, 40); a.add(5, 22, 5); // ptr C

    // View-space edge vectors e1 = B - A, e2 = C - A
    a.lfd(1, 0, 3); a.lfd(2, 8, 3); a.lfd(3, 16, 3);
    a.lfd(4, 0, 4); a.lfd(5, 8, 4); a.lfd(6, 16, 4);
    a.lfd(7, 0, 5); a.lfd(8, 8, 5); a.lfd(9, 16, 5);
    a.fsub(4, 4, 1); a.fsub(5, 5, 2); a.fsub(6, 6, 3); // e1 = (f4,f5,f6)
    a.fsub(7, 7, 1); a.fsub(8, 8, 2); a.fsub(9, 9, 3); // e2 = (f7,f8,f9)
    // Cross product N = e1 x e2 -> (f10, f11, f12)
    a.fmul(10, 5, 9); a.fnmsub(10, 6, 8, 10);
    a.fmul(11, 6, 7); a.fnmsub(11, 4, 9, 11);
    a.fmul(12, 4, 8); a.fnmsub(12, 5, 7, 12);

    // Backface cull in shaded mode (skip if N.z >= 0; keep all edges in wireframe? cull backfaces too for clean CAD look!)
    a.lfd(0, kZero, 2);
    a.fcmpu(0, 12, 0);
    a.bge("fc_next");

    // Normalize N
    a.fmul(13, 10, 10); a.fmadd(13, 11, 11, 13); a.fmadd(13, 12, 12, 13);
    a.lfd(0, kEps, 2); a.fcmpu(0, 13, 0); a.ble("fc_next");
    a.fsqrt(13, 13);
    a.fdiv(10, 10, 13); a.fdiv(11, 11, 13); a.fdiv(12, 12, 13);

    // Lambertian diffuse = max(0, dot(N, L))
    a.lfd(0, kLx, 2); a.fmul(13, 10, 0);
    a.lfd(0, kLy, 2); a.fmadd(13, 11, 0, 13);
    a.lfd(0, kLz, 2); a.fmadd(13, 12, 0, 13);
    a.lfd(0, kZero, 2); a.fcmpu(0, 13, 0); a.bge("fc_dok"); a.fmr(13, 0);
    a.label("fc_dok");
    // shade = kAmb + kDiffW * diff
    a.lfd(0, kDiffW, 2); a.lfd(1, kAmb, 2); a.fmadd(13, 13, 0, 1);

    // Fresnel specular rim: t = 1 - fabs(nz); spec = kSpecW * t^4
    fabs_(12, 12);
    a.lfd(0, kOne, 2); a.fsub(12, 0, 12);
    a.fmul(12, 12, 12); a.fmul(12, 12, 12);
    a.lfd(0, kSpecW, 2); a.fmul(12, 12, 0);

    // Shade RGB channels and pack 0x00RRGGBB into r24
    auto shadeCh = [&](int16_t chOff, uint32_t shift) {
        a.lbz(6, chOff, 15);
        i2dP(1, 6, 7);
        a.lfd(0, k255, 2);
        a.fmul(1, 1, 13);   // base * shade
        a.fmadd(1, 12, 0, 1); // + spec * 255
        a.lfd(0, kZero, 2); a.fcmpu(0, 1, 0); a.bge("sc0_" + std::to_string(chOff)); a.fmr(1, 0);
        a.label("sc0_" + std::to_string(chOff));
        a.lfd(0, k255, 2); a.fcmpu(0, 1, 0); a.ble("sc1_" + std::to_string(chOff)); a.fmr(1, 0);
        a.label("sc1_" + std::to_string(chOff));
        d2i(6, 1);
        if (shift) a.slwi(6, 6, shift);
        if (shift == 16) a.mr(24, 6);
        else a.add(24, 24, 6);
    };
    shadeCh(8, 16);
    shadeCh(9, 8);
    shadeCh(10, 0);

    // avgZ = (za + zb + zc)
    a.lfd(1, 16, 3); a.lfd(2, 16, 4); a.lfd(3, 16, 5);
    a.fadd(1, 1, 2); a.fadd(1, 1, 3);
    a.stfd(1, 0, 21);
    a.stw(24, 8, 21);
    a.stw(23, 12, 21);
    a.addi(21, 21, 16);
    a.addi(20, 20, 1);

    a.label("fc_next");
    a.addi(15, 15, 12);
    a.addi(23, 23, 1);
    a.cmpw(23, 17); a.blt("fc_loop");
    a.stw(20, kVisCount, 2);

    // Painter's Algorithm insertion sort: descending avgZ (farthest back first!)
    a.addi(21, 2, kVisBase);
    a.li(3, 1);
    a.label("ps_outer");
    a.cmpw(3, 20); a.bge("ps_done");
    a.slwi(4, 3, 4); a.add(4, 21, 4);
    a.lfd(1, 0, 4); a.lwz(5, 8, 4); a.lwz(6, 12, 4);
    a.addi(7, 3, -1);
    a.label("ps_inner");
    a.cmpwi(7, 0); a.blt("ps_ins");
    a.slwi(8, 7, 4); a.add(8, 21, 8);
    a.lfd(2, 0, 8);
    a.fcmpu(0, 2, 1); a.bge("ps_ins");
    // shift slot[j] -> slot[j+1]
    a.stfd(2, 16, 8);
    a.lwz(9, 8, 8); a.stw(9, 24, 8);
    a.lwz(9, 12, 8); a.stw(9, 28, 8);
    a.addi(7, 7, -1);
    a.b("ps_inner");
    a.label("ps_ins");
    a.addi(7, 7, 1); a.slwi(8, 7, 4); a.add(8, 21, 8);
    a.stfd(1, 0, 8); a.stw(5, 8, 8); a.stw(6, 12, 8);
    a.addi(3, 3, 1);
    a.b("ps_outer");
    a.label("ps_done");

    // Rasterize sorted visible faces
    a.lwz(3, kCurMesh, 2); a.slwi(3, 3, 4); a.addi(4, 2, kMeshDesc); a.add(4, 4, 3);
    a.lwz(15, 4, 4); a.add(15, 2, 15); // tris base
    a.addi(21, 2, kVisBase);
    a.addi(22, 2, kXformBase);
    a.li(23, 0);
    a.label("rs_loop");
    a.cmpw(23, 20); a.bge("rs_done");
    a.lwz(24, 8, 21);  // shaded RGB
    a.lwz(3, 12, 21);  // triIdx
    a.mulli(3, 3, 12); a.add(3, 15, 3);
    a.lhz(4, 0, 3); a.lhz(5, 2, 3); a.lhz(6, 4, 3);
    a.mulli(4, 4, 40); a.add(4, 22, 4);
    a.mulli(5, 5, 40); a.add(5, 22, 5);
    a.mulli(6, 6, 40); a.add(6, 22, 6);
    // Use r25..r30 for (x0,y0,x1,y1,x2,y2)!
    a.lfd(1, 24, 4); d2i(25, 1); a.lfd(1, 32, 4); d2i(26, 1);
    a.lfd(1, 24, 5); d2i(27, 1); a.lfd(1, 32, 5); d2i(28, 1);
    a.lfd(1, 24, 6); d2i(29, 1); a.lfd(1, 32, 6); d2i(30, 1);
    a.lwz(3, kWireMode, 2);
    a.cmpwi(3, 0); a.bne("rs_wire");
    a.bl("fill_tri");
    a.b("rs_next");
    a.label("rs_wire");
    a.lis(24, 0x0038); a.ori(24, 24, 0xF0FF); // electric cyan wireframe
    a.mr(3, 25); a.mr(4, 26); a.mr(5, 27); a.mr(6, 28); a.bl("draw_line");
    a.mr(3, 27); a.mr(4, 28); a.mr(5, 29); a.mr(6, 30); a.bl("draw_line");
    a.mr(3, 29); a.mr(4, 30); a.mr(5, 25); a.mr(6, 26); a.bl("draw_line");
    a.label("rs_next");
    a.addi(21, 21, 16);
    a.addi(23, 23, 1);
    a.b("rs_loop");
    a.label("rs_done");

    // Blit 320x216 -> 576x384 at (8, 34)
    a.lwz(3, kWinPtr, 2); a.callTVector(impOff(13));
    setRect(kCanX, kCanY, static_cast<int16_t>(kCanX + kCanW), static_cast<int16_t>(kCanY + kCanH));
    a.lwz(3, kGwPtr, 2); a.addi(3, 3, 2);
    a.lwz(4, kWinPtr, 2); a.addi(4, 4, 2);
    a.addi(5, 2, kSrcRect); a.addi(6, 2, kRect);
    a.li(7, 0); a.li(8, 0);
    a.callTVector(impOff(35));

    // Measure MIPS & draw bottom HUD
    a.addi(3, 2, kUs1); a.callTVector(impOff(36));
    a.lwz(3, static_cast<int16_t>(kUs0 + 4), 2);
    a.lwz(4, static_cast<int16_t>(kUs1 + 4), 2);
    a.subf(3, 3, 4);
    a.cmpwi(3, 1); a.bge("c3_us_ok"); a.li(3, 1);
    a.label("c3_us_ok");
    i2dP(1, 3, 5); a.lfd(0, kInsnPerFrame, 2); a.fdiv(1, 0, 1); a.stfd(1, kLastMips, 2);

    setRGB(0x1600, 0x1B00, 0x2800);
    paintRect(0, 418, kWinW, kWinH);
    a.addi(3, 2, kCStr);
    a.addi(4, 2, kStrHudFmt);
    a.lwz(5, kCurMesh, 2); a.slwi(5, 5, 4); a.addi(6, 2, kMeshNameC); a.add(5, 6, 5);
    a.lwz(6, kVisCount, 2);
    a.lwz(7, kTotTris, 2);
    a.lwz(8, kWireMode, 2); a.cmpwi(8, 0); a.bne("c3_hw");
    a.addi(8, 2, kStrShadedC); a.b("c3_hf");
    a.label("c3_hw"); a.addi(8, 2, kStrWireC);
    a.label("c3_hf");
    a.lfd(1, kLastMips, 2);
    a.callTVector(impOff(37));

    a.addi(3, 2, kCStr); a.callTVector(impOff(38));
    a.cmpwi(3, 76); a.ble("c3_hl"); a.li(3, 76);
    a.label("c3_hl"); a.stb(3, kPStr, 2);
    a.li(4, 0); a.addi(5, 2, kCStr); a.addi(6, 2, static_cast<int16_t>(kPStr + 1));
    a.label("c3_hc"); a.cmpw(4, 3); a.bge("c3_hd");
    a.add(7, 5, 4); a.lbz(8, 0, 7); a.stbx(8, 6, 4); a.addi(4, 4, 1); a.b("c3_hc");
    a.label("c3_hd");
    a.li(3, 3); a.callTVector(impOff(21));
    a.li(3, 10); a.callTVector(impOff(22));
    setRGB(0x8800, 0xE800, 0xFF00);
    a.li(3, 10); a.li(4, 431); a.callTVector(impOff(18));
    a.addi(3, 2, kPStr); a.callTVector(impOff(23));

    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    // =========================================================================
    // fill_tri(): flat-shaded scanline rasterizer (r25..r30 = x0,y0,x1,y1,x2,y2; r24 = rgb)
    // Preserves r15, r20, r21, r22, r23
    // =========================================================================
    a.label("fill_tri");
    a.stwu(1, -64, 1);
    a.stw(15, 24, 1); a.stw(20, 28, 1); a.stw(21, 32, 1); a.stw(22, 36, 1); a.stw(23, 40, 1);
    // Sort by y ascending: (25,26), (27,28), (29,30)
    a.cmpw(26, 28); a.ble("ft_s1"); a.mr(3, 25); a.mr(25, 27); a.mr(27, 3); a.mr(3, 26); a.mr(26, 28); a.mr(28, 3);
    a.label("ft_s1");
    a.cmpw(28, 30); a.ble("ft_s2"); a.mr(3, 27); a.mr(27, 29); a.mr(29, 3); a.mr(3, 28); a.mr(28, 30); a.mr(30, 3);
    a.label("ft_s2");
    a.cmpw(26, 28); a.ble("ft_s3"); a.mr(3, 25); a.mr(25, 27); a.mr(27, 3); a.mr(3, 26); a.mr(26, 28); a.mr(28, 3);
    a.label("ft_s3");
    a.cmpw(26, 30); a.beq("ft_ret");
    a.cmpwi(30, 0); a.blt("ft_ret");
    a.cmpwi(26, kRtH); a.bge("ft_ret");

    a.lwz(15, kGwBase, 2);
    a.lwz(20, kGwRowBytes, 2);
    // Precompute long-edge slope dxL = (x2-x0)/(y2-y0) -> f10
    a.subf(3, 25, 29); i2dS(1, 3, 5);
    a.subf(3, 26, 30); i2dS(2, 3, 5);
    a.fdiv(10, 1, 2);
    i2dS(11, 25, 5); // f11 = x0

    // Scanline y from max(0,y0) to min(kRtH-1,y2)
    a.mr(21, 26); a.cmpwi(21, 0); a.bge("ft_y0"); a.li(21, 0);
    a.label("ft_y0");
    a.mr(22, 30); a.cmpwi(22, static_cast<int16_t>(kRtH - 1)); a.ble("ft_y1"); a.li(22, static_cast<int16_t>(kRtH - 1));
    a.label("ft_y1");
    // Short slopes: top f12 = (x1-x0)/(y1-y0), bot f13 = (x2-x1)/(y2-y1)
    a.lfd(12, kZero, 2); a.lfd(13, kZero, 2);
    a.cmpw(26, 28); a.beq("ft_no_top");
    a.subf(3, 25, 27); i2dS(1, 3, 5); a.subf(3, 26, 28); i2dS(2, 3, 5); a.fdiv(12, 1, 2);
    a.label("ft_no_top");
    a.cmpw(28, 30); a.beq("ft_no_bot");
    a.subf(3, 27, 29); i2dS(1, 3, 5); a.subf(3, 28, 30); i2dS(2, 3, 5); a.fdiv(13, 1, 2);
    a.label("ft_no_bot");

    a.mr(23, 15);
    a.li(3, 0); a.cmpwi(21, 0); a.beq("ft_rp_ok");
    a.label("ft_rp_m"); a.add(23, 23, 20); a.addi(3, 3, 1); a.cmpw(3, 21); a.blt("ft_rp_m");
    a.label("ft_rp_ok");

    a.label("ft_yloop");
    a.cmpw(21, 22); a.bgt("ft_ret");
    // xL = x0 + (y - y0) * f10
    a.subf(3, 26, 21); i2dS(1, 3, 5); a.fmadd(1, 1, 10, 11); d2i(4, 1);
    a.cmpw(21, 28); a.bge("ft_bot");
    a.subf(3, 26, 21); i2dS(1, 3, 5); a.fmadd(1, 1, 12, 11); d2i(6, 1); a.b("ft_span");
    a.label("ft_bot");
    a.subf(3, 28, 21); i2dS(1, 3, 5); i2dS(2, 27, 5); a.fmadd(1, 1, 13, 2); d2i(6, 1);
    a.label("ft_span");
    a.cmpw(4, 6); a.ble("ft_lr_ok"); a.mr(3, 4); a.mr(4, 6); a.mr(6, 3);
    a.label("ft_lr_ok");
    a.cmpwi(4, 0); a.bge("ft_cl"); a.li(4, 0);
    a.label("ft_cl");
    a.cmpwi(6, static_cast<int16_t>(kRtW - 1)); a.ble("ft_cr"); a.li(6, static_cast<int16_t>(kRtW - 1));
    a.label("ft_cr");
    a.label("ft_xloop");
    a.cmpw(4, 6); a.bgt("ft_xnext");
    a.slwi(7, 4, 2); stwx(24, 23, 7);
    a.addi(4, 4, 1); a.b("ft_xloop");
    a.label("ft_xnext");
    a.add(23, 23, 20);
    a.addi(21, 21, 1);
    a.b("ft_yloop");

    a.label("ft_ret");
    a.lwz(15, 24, 1); a.lwz(20, 28, 1); a.lwz(21, 32, 1); a.lwz(22, 36, 1); a.lwz(23, 40, 1);
    a.addi(1, 1, 64); a.blr();

    // =========================================================================
    // draw_line(r3=x0, r4=y0, r5=x1, r6=y1; r24=rgb)
    // =========================================================================
    a.label("draw_line");
    a.stwu(1, -64, 1);
    a.stw(15, 24, 1); a.stw(20, 28, 1);
    a.subf(7, 3, 5); a.cmpwi(7, 0); a.bge("dl_ax"); a.neg(7, 7); a.label("dl_ax");
    a.subf(8, 4, 6); a.cmpwi(8, 0); a.bge("dl_ay"); a.neg(8, 8); a.label("dl_ay");
    a.cmpw(7, 8); a.bge("dl_st"); a.mr(7, 8); a.label("dl_st");
    a.cmpwi(7, 0); a.beq("dl_ret");
    a.subf(8, 3, 5); i2dS(1, 8, 9); i2dP(2, 7, 9); a.fdiv(10, 1, 2); // dx
    a.subf(8, 4, 6); i2dS(1, 8, 9); a.fdiv(11, 1, 2);                // dy
    i2dS(12, 3, 9); i2dS(13, 4, 9);                                  // fx, fy
    a.lwz(15, kGwBase, 2);
    a.lwz(20, kGwRowBytes, 2);
    a.li(8, 0);
    a.label("dl_loop");
    a.cmpw(8, 7); a.bgt("dl_ret");
    d2i(3, 12); d2i(4, 13);
    a.cmpwi(3, 0); a.blt("dl_sk"); a.cmpwi(3, kRtW); a.bge("dl_sk");
    a.cmpwi(4, 0); a.blt("dl_sk"); a.cmpwi(4, kRtH); a.bge("dl_sk");
    a.mulli(4, 4, static_cast<int16_t>(kRtW * 4));
    // Wait: kRtW * 4 = 1280 fits in int16_t! Use exact gwRowBytes loop? No, 1280 == kGwRowBytes!
    a.add(4, 15, 4); a.slwi(3, 3, 2); stwx(24, 4, 3);
    a.label("dl_sk");
    a.fadd(12, 12, 10); a.fadd(13, 13, 11);
    a.addi(8, 8, 1); a.b("dl_loop");
    a.label("dl_ret");
    a.lwz(15, 24, 1); a.lwz(20, 28, 1);
    a.addi(1, 1, 64); a.blr();

    // =========================================================================
    // draw_ui(): Toolbar + frame + 3D render + HUD
    // =========================================================================
    a.label("draw_ui");
    a.mflr(0); a.stw(0, 8, 1); a.stwu(1, -64, 1);
    setRGB(0x1800, 0x1D00, 0x2A00);
    paintRect(0, 0, kWinW, kWinH);
    a.li(3, 3); a.callTVector(impOff(21));
    a.li(3, 10); a.callTVector(impOff(22));

    a.lwz(18, kCurMesh, 2);
    for (int i = 0; i < 8; ++i) {
        if (i < 4) {
            std::string offLbl = "c3_boff" + std::to_string(i);
            std::string txtLbl = "c3_btxt" + std::to_string(i);
            a.cmpwi(18, static_cast<int16_t>(i)); a.bne(offLbl);
            setRGB(0x1800, 0xA800, 0xFF00);
            paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0x0800, 0x1000, 0x1C00);
            a.b(txtLbl);
            a.label(offLbl);
            setRGB(0x2A00, 0x3200, 0x4600);
            paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0xE800, 0xF000, 0xFF00);
            a.label(txtLbl);
            a.li(3, static_cast<int16_t>(kBL[i] + 7)); a.li(4, 18); a.callTVector(impOff(18));
            a.addi(3, 2, static_cast<int16_t>(kBtnStr + i * 12)); a.callTVector(impOff(23));
        } else {
            setRGB(0x3200, 0x2C00, 0x4800);
            paintRect(kBL[i], 5, kBR[i], 24);
            setRGB(0xFF00, 0xDC00, 0x7000);
            a.li(3, static_cast<int16_t>(kBL[i] + 9)); a.li(4, 18); a.callTVector(impOff(18));
            if (i == 4) {
                a.lwz(3, kWireMode, 2); a.cmpwi(3, 0); a.bne("c3_bw");
                a.addi(3, 2, kStrBtnWire); a.b("c3_bd");
                a.label("c3_bw"); a.addi(3, 2, kStrBtnShade);
                a.label("c3_bd"); a.callTVector(impOff(23));
            } else if (i == 5) {
                a.lwz(3, kAutoSpin, 2); a.cmpwi(3, 0); a.bne("c3_bs");
                a.addi(3, 2, kStrBtnSpin); a.b("c3_bs2");
                a.label("c3_bs"); a.addi(3, 2, kStrBtnHold);
                a.label("c3_bs2"); a.callTVector(impOff(23));
            } else {
                a.addi(3, 2, static_cast<int16_t>(kBtnStr + i * 12)); a.callTVector(impOff(23));
            }
        }
        setRGB(0x5200, 0x6200, 0x8000);
        frameRect(kBL[i], 5, kBR[i], 24);
    }

    setRGB(0x3800, 0x4800, 0x6800);
    frameRect(static_cast<int16_t>(kCanX - 1), static_cast<int16_t>(kCanY - 1),
              static_cast<int16_t>(kCanX + kCanW + 1), static_cast<int16_t>(kCanY + kCanH + 1));

    a.bl("render_3d_and_hud");
    a.addi(1, 1, 64); a.lwz(0, 8, 1); mtlr0(); a.blr();

    if (!a.resolve()) return false;
    return packageSimplePPCApp("3D Solid Renderer (PPC)", a.code, data, imps, outDataFork, outRsrc);
}

} // namespace mac
