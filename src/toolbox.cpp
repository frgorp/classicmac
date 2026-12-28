#include "toolbox.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace mac {

Toolbox::Toolbox(Memory& mem, M68kCPU& cpu, QuickDraw& qd)
    : mem_(mem), cpu_(cpu), qd_(qd), colorQD_(mem, qd), web_(qd) {
    cpu_.setTrapHandler([this](uint16_t op, M68kCPU&) {
        handleTrap(op);
    });
    colorQD_.setResourceLoader([this](uint32_t type, int16_t id, std::vector<uint8_t>& outData) -> bool {
        if (const ResourceEntry* e = findAppResource(type, id)) {
            outData = e->data;
            return true;
        }
        uint32_t h = vfs_.loadResourceHandle(mem_, type, id, false, true);
        if (!h) return false;
        uint32_t p = mem_.derefHandle(h);
        uint32_t sz = mem_.getHandleSize(h);
        if (!p || sz == 0) return false;
        outData.resize(sz);
        mem_.readBytes(p, outData.data(), sz);
        return true;
    });
    reset();
}

void Toolbox::reset() {
    shutdownRequested_ = 0;
    appRunning_ = false;
    appCrashed_ = false;
    crashDialogDrawn_ = false;
    breakOnEventHit_ = false;
    appHasHiResHeader_ = false;
    savedDesktopHiRes_ = false;
    resolutionFallbackActive_ = false;
    colorQD640Active_ = false;
    consecutiveNullEvents_ = 0;
    consecutiveTickPolls_ = 0;
    idleYieldFrame_ = false;
    appName_.clear();
    vfs_.reset();
    sane_.reset();
    colorQD_.reset();
    windows_.clear();
    menus_.clear();
    controls_.clear();
    dialogs_.clear();
    lists_.clear();
    for (auto& s : paramText_) s.clear();
    loadedSegments_.clear();
    loadedSegHandles_.clear();
    jtInitialBytes_.clear();
    patchedTraps_.clear();
    maskTableAddr_ = 0;
    evQElPool_.fill(0);
    evQElCursor_ = 0;
    trampolineReturnPC_ = 0;
    loadSegFinishTramp_ = 0;
    cdefFinishTramp_ = 0;
    dbBackFinishTramp_ = 0;
    userItemFinishTramp_ = 0;
    mdefFinishTramp_ = 0;
    mixedModeFinishTramp_ = 0;
    actionFinishTramp_ = 0;
    tmFinishTramp_ = 0;
    wdefFinishTramp_ = 0;
    aeFinishTramp_ = 0;
    nmFinishTramp_ = 0;
    ldefFinishTramp_ = 0;
    guestProcFinishTramp_ = 0;
    guestProcDepth_ = 0;
    guestProcReturned_ = false;
    mixedModeActive_ = false;
    cdefDepth_ = 0;
    cdefReturned_ = false;
    dbBackDepth_ = 0;
    dbBackReturned_ = false;
    userItemDepth_ = 0;
    userItemReturned_ = false;
    mdefDepth_ = 0;
    mdefReturned_ = false;
    mixedModeDepth_ = 0;
    mixedModeReturned_ = false;
    actionDepth_ = 0;
    actionReturned_ = false;
    tmDepth_ = 0;
    tmReturned_ = false;
    wdefDepth_ = 0;
    wdefReturned_ = false;
    aeDepth_ = 0;
    aeReturned_ = false;
    nmDepth_ = 0;
    nmReturned_ = false;
    ldefDepth_ = 0;
    ldefReturned_ = false;
    fScaleDisable_ = false;
    fmOutPtr_ = 0;
    scrapHandle_ = 0;
    scrapNamePtr_ = 0;
    aeHandlers_.clear();
    aeDescs_.clear();
    pendingAEEvents_.clear();
    aeCoercionHandlers_.clear();
    aeSpecialHandlers_.clear();
    aeCurrentEventType_ = 0;
    aeCurrentEventHandle_ = 0;
    aeInteractionLevel_ = 0;
    iconSuites_.clear();
    resetFinderLabels();
    oappAutoQueued_ = false;
    nmQueue_.clear();
    lastNotificationText_.clear();
    colorPicker_ = {};
    dragSessions_.clear();
    nextDragRef_ = 0x00400001u;
    intl0Handle_ = 0;
    hmBalloonsEnabled_ = false;
    hmBalloonVisible_ = false;
    hmFont_ = FONT_GENEVA;
    hmFontSize_ = 9;
    hmHelpMenuHandle_ = 0;
    hmBalloonWindowPtr_ = 0;
    hmBalloonText_.clear();
    hmBalloonRect_ = {};
    hmDialogResID_ = -1;
    hmMenuResIDs_.clear();
    editionMgrInited_ = false;
    editionSections_.clear();
    editionContainers_.clear();
    openEditions_.clear();
    moviesEntered_ = false;
    moviesLastErr_ = 0;
    moviesStickyErr_ = 0;
    movies_.clear();
    nextMovieId_ = 0x00500001u;
    openMovieFiles_.clear();
    nextMovieFileRef_ = 300;
    resetThreadsState();
    serialPorts_[0] = {};
    serialPorts_[1] = {};
    gworlds_.clear();
    pixMapStates_.clear();
    tsmAwareApp_ = false;
    tsmDocs_.clear();
    activeTsmDocId_ = 0;
    nextTsmDocId_ = 0x00700001u;
    tsmScript_ = 0;
    tsmLang_ = 0;
    tcpStreams_.clear();
    videoDriverMode_ = 131;
    videoDriverGray_ = false;
    videoDriverGammaPtr_ = 0;
    slotVideoRsrcPtr_ = 0;
    pictInfoSessions_.clear();
    nextPictInfoId_ = 0x00900001u;
    nbpNames_.clear();
    atalkSelfSend_ = false;
    nextAtalkSkt_ = 128;
    crmQueue_.clear();
    crmHeaderPtr_ = 0;
    crmInited_ = false;
    cmInited_ = false;
    tmInited_ = false;
    ftInited_ = false;
    vblTasks_.clear();
    vblCallbackCount_ = 0;
    mem_.write16(0x0160, 0);   // VBLQueue.qFlags
    mem_.write32(0x0162, 0);   // VBLQueue.qHead
    mem_.write32(0x0166, 0);   // VBLQueue.qTail
    speechChannels_.clear();
    systemSpeech_ = {};
    nextSpeechAudioIndex_ = 1;
    shutdownProcs_.clear();
    sleepQueue_.clear();
    cpuIdleEnabled_ = true;
    lastIdleUpdateTick_ = 0;
    serialPowerA_ = true;
    serialPowerB_ = true;
    sleepTimeout_ = 15;
    hardDiskTimeout_ = 10;
    classicGrafPorts_.clear();
    menuTrack_ = {};
    growTrack_ = {};
    dragTrack_ = {};
    teClickTrack_ = {};
    lastTEClickTick_ = 0;
    lastTEClickPt_ = {};
    teScrapText_.clear();
    webUsedInApp_ = false;
    webNeedsRepaint_ = false;
    webViewportLocal_ = {};
    webViewportGlobal_ = {};
    lastWebClickTick_ = 0;
    lastWebClickPt_ = {};
    webUrlFocused_ = false;
    webUrlDragging_ = false;
    webUrlDragMoved_ = false;
    webUrlDragStartX_ = 0;
    webUrlEditText_.clear();
    webUrlSelAnchor_ = 0;
    webUrlCursorPos_ = 0;
    webUrlScrollX_ = 0;
    webUrlRectLocal_ = {};
    webUrlRectGlobal_ = {};
    webUrlHoverCursor_ = false;
    webUrlBlinkStartTick_ = 0;
    webUrlLastBlinkPhase_ = 0;
    lastWebUrlClickTick_ = 0;
    lastWebUrlClickX_ = 0;
    webUrlClickCount_ = 0;
    lastWebUrl_.clear();
    lastWebTitle_.clear();
    lastWebStatus_.clear();
    lastWebHtmlSize_ = 0;
    lastWebContentH_ = 0;
    lastWebScrollY_ = 0;
    ctrlTrack_ = {};
    tmTasks_.clear();
    stdFile_ = {};
    alertTrack_ = {};
    dbStream_ = {};
    soundDriverAsyncPB_ = 0;
    pendingLoadSeg_ = {};
    events_.clear();
    clearTrapLog();
    breakOnEventHit_ = false;
    qdGlobalsPtr_ = 0;
    currentPort_ = 0;
    screenPort_ = 0;
    mainGDeviceHandle_ = 0;
    mainPixMapHandle_ = 0;
    resLoadEnabled_ = true;
    hasCustomCursor_ = false;
    cursorHidden_ = false;
    cursorHideLevel_ = 0;
    cursorHiddenConsecutiveFrames_ = 0;
    prOpen_ = false;
    prDocOpen_ = false;
    prErr_ = 0;
    prActivePort_ = 0;
    prSavedPort_ = 0;
    prOwnedPort_ = false;
    prPagesOpened_ = 0;
    prPagesClosed_ = 0;
    initBuiltinComponents();
    keyMap_.fill(0);
    hilitedMenuID_ = 0;
    openMenuIdx_ = -1;
    outputVolume_ = 0x01000100u;
    sysBeepVolume_ = 0x01000100u;
    sysBeepEnabled_ = true;
    smFontForce_ = 0;
    smIntlForce_ = 0;
    smKeyScript_ = 0;
    lastKeyDownModifiers_ = 0;
    ticks_ = 0;
    lastModalDrawTick_ = 0xFFFFFFFFu;
    lastModalDialogPtr_ = 0;
    beepPending_ = false;
    scrapInfoPtr_ = 0;
    scrapEntries_.clear();
    unloadedScrapEntries_.clear();
    scrapText_.clear();
    lastSyncedHostClip_.clear();
    scrapCount_ = 1;
    scrapState_ = 1;
    cpOverrideEnabled_ = false;
    cpOverrideAccept_ = true;
    cpOverrideColor_ = {0, 0, 0};
    prDialogOverrideEnabled_ = false;
    prDialogOverrideAccept_ = false;
}

void Toolbox::stopApplication() {
    bool restoreDisplay = resolutionFallbackActive_ || colorQD640Active_;
    bool targetHiRes = savedDesktopHiRes_;
    if (audio_) audio_->stopChannel(-1);
    appRunning_ = false;
    appCrashed_ = false;
    crashDialogDrawn_ = false;
    breakOnEventHit_ = false;
    appHasHiResHeader_ = false;
    resolutionFallbackActive_ = false;
    colorQD640Active_ = false;
    cpu_.halted = true;
    windows_.clear();
    menus_.clear();
    controls_.clear();
    dialogs_.clear();
    lists_.clear();
    for (auto& s : paramText_) s.clear();
    loadedSegments_.clear();
    loadedSegHandles_.clear();
    jtInitialBytes_.clear();
    patchedTraps_.clear();
    maskTableAddr_ = 0;
    evQElPool_.fill(0);
    evQElCursor_ = 0;
    trampolineReturnPC_ = 0;
    loadSegFinishTramp_ = 0;
    cdefFinishTramp_ = 0;
    dbBackFinishTramp_ = 0;
    userItemFinishTramp_ = 0;
    mdefFinishTramp_ = 0;
    mixedModeFinishTramp_ = 0;
    actionFinishTramp_ = 0;
    tmFinishTramp_ = 0;
    wdefFinishTramp_ = 0;
    aeFinishTramp_ = 0;
    nmFinishTramp_ = 0;
    ldefFinishTramp_ = 0;
    guestProcFinishTramp_ = 0;
    guestProcDepth_ = 0;
    guestProcReturned_ = false;
    mixedModeActive_ = false;
    cdefDepth_ = 0;
    cdefReturned_ = false;
    dbBackDepth_ = 0;
    dbBackReturned_ = false;
    userItemDepth_ = 0;
    userItemReturned_ = false;
    mdefDepth_ = 0;
    mdefReturned_ = false;
    mixedModeDepth_ = 0;
    mixedModeReturned_ = false;
    actionDepth_ = 0;
    actionReturned_ = false;
    tmDepth_ = 0;
    tmReturned_ = false;
    wdefDepth_ = 0;
    wdefReturned_ = false;
    aeDepth_ = 0;
    aeReturned_ = false;
    nmDepth_ = 0;
    nmReturned_ = false;
    ldefDepth_ = 0;
    ldefReturned_ = false;
    fScaleDisable_ = false;
    fmOutPtr_ = 0;
    scrapHandle_ = 0;
    scrapNamePtr_ = 0;
    aeHandlers_.clear();
    aeDescs_.clear();
    pendingAEEvents_.clear();
    aeCoercionHandlers_.clear();
    aeSpecialHandlers_.clear();
    aeCurrentEventType_ = 0;
    aeCurrentEventHandle_ = 0;
    aeInteractionLevel_ = 0;
    iconSuites_.clear();
    resetFinderLabels();
    oappAutoQueued_ = false;
    nmQueue_.clear();
    lastNotificationText_.clear();
    colorPicker_ = {};
    dragSessions_.clear();
    nextDragRef_ = 0x00400001u;
    intl0Handle_ = 0;
    hmBalloonsEnabled_ = false;
    hmBalloonVisible_ = false;
    hmFont_ = FONT_GENEVA;
    hmFontSize_ = 9;
    hmHelpMenuHandle_ = 0;
    hmBalloonWindowPtr_ = 0;
    hmBalloonText_.clear();
    hmBalloonRect_ = {};
    hmDialogResID_ = -1;
    hmMenuResIDs_.clear();
    editionMgrInited_ = false;
    editionSections_.clear();
    editionContainers_.clear();
    openEditions_.clear();
    moviesEntered_ = false;
    moviesLastErr_ = 0;
    moviesStickyErr_ = 0;
    movies_.clear();
    nextMovieId_ = 0x00500001u;
    openMovieFiles_.clear();
    nextMovieFileRef_ = 300;
    resetThreadsState();
    serialPorts_[0] = {};
    serialPorts_[1] = {};
    gworlds_.clear();
    pixMapStates_.clear();
    tsmAwareApp_ = false;
    tsmDocs_.clear();
    activeTsmDocId_ = 0;
    nextTsmDocId_ = 0x00700001u;
    tsmScript_ = 0;
    tsmLang_ = 0;
    tcpStreams_.clear();
    videoDriverMode_ = 131;
    videoDriverGray_ = false;
    videoDriverGammaPtr_ = 0;
    slotVideoRsrcPtr_ = 0;
    pictInfoSessions_.clear();
    nextPictInfoId_ = 0x00900001u;
    nbpNames_.clear();
    atalkSelfSend_ = false;
    nextAtalkSkt_ = 128;
    crmQueue_.clear();
    crmHeaderPtr_ = 0;
    crmInited_ = false;
    cmInited_ = false;
    tmInited_ = false;
    ftInited_ = false;
    vblTasks_.clear();
    vblCallbackCount_ = 0;
    mem_.write16(0x0160, 0);   // VBLQueue.qFlags
    mem_.write32(0x0162, 0);   // VBLQueue.qHead
    mem_.write32(0x0166, 0);   // VBLQueue.qTail
    speechChannels_.clear();
    systemSpeech_ = {};
    nextSpeechAudioIndex_ = 1;
    shutdownProcs_.clear();
    sleepQueue_.clear();
    cpuIdleEnabled_ = true;
    lastIdleUpdateTick_ = 0;
    serialPowerA_ = true;
    serialPowerB_ = true;
    sleepTimeout_ = 15;
    hardDiskTimeout_ = 10;
    classicGrafPorts_.clear();
    menuTrack_ = {};
    growTrack_ = {};
    dragTrack_ = {};
    teClickTrack_ = {};
    lastTEClickTick_ = 0;
    lastTEClickPt_ = {};
    teScrapText_.clear();
    webUsedInApp_ = false;
    webNeedsRepaint_ = false;
    webViewportLocal_ = {};
    webViewportGlobal_ = {};
    lastWebClickTick_ = 0;
    lastWebClickPt_ = {};
    webUrlFocused_ = false;
    webUrlDragging_ = false;
    webUrlDragMoved_ = false;
    webUrlDragStartX_ = 0;
    webUrlEditText_.clear();
    webUrlSelAnchor_ = 0;
    webUrlCursorPos_ = 0;
    webUrlScrollX_ = 0;
    webUrlRectLocal_ = {};
    webUrlRectGlobal_ = {};
    webUrlHoverCursor_ = false;
    webUrlBlinkStartTick_ = 0;
    webUrlLastBlinkPhase_ = 0;
    lastWebUrlClickTick_ = 0;
    lastWebUrlClickX_ = 0;
    webUrlClickCount_ = 0;
    lastWebUrl_.clear();
    lastWebTitle_.clear();
    lastWebStatus_.clear();
    lastWebHtmlSize_ = 0;
    lastWebContentH_ = 0;
    lastWebScrollY_ = 0;
    ctrlTrack_ = {};
    tmTasks_.clear();
    stdFile_ = {};
    alertTrack_ = {};
    dbStream_ = {};
    soundDriverAsyncPB_ = 0;
    pendingLoadSeg_ = {};
    events_.clear();
    appName_.clear();
    mainGDeviceHandle_ = 0;
    mainPixMapHandle_ = 0;
    scrapInfoPtr_ = 0;
    hasCustomCursor_ = false;
    cursorHidden_ = false;
    cursorHideLevel_ = 0;
    cursorHiddenConsecutiveFrames_ = 0;
    prOpen_ = false;
    prDocOpen_ = false;
    prErr_ = 0;
    prActivePort_ = 0;
    prSavedPort_ = 0;
    prOwnedPort_ = false;
    prPagesOpened_ = 0;
    prPagesClosed_ = 0;
    initBuiltinComponents();
    keyMap_.fill(0);
    lastModalDrawTick_ = 0xFFFFFFFFu;
    lastModalDialogPtr_ = 0;
    qd_.clearTargetSurface();
    if (restoreDisplay) {
        mem_.setScreenMode(targetHiRes);
        qd_.setHiResMode(targetHiRes);
    }
}

const std::deque<TrapLogEntry>& Toolbox::trapLog() const {
    if (trapLogDirty_) {
        trapLogCache_.clear();
        size_t start = (rawTrapCount_ < kTrapLogCap) ? 0 : rawTrapHead_;
        for (size_t i = 0; i < rawTrapCount_; ++i) {
            const auto& r = rawTrapLog_[(start + i) % kTrapLogCap];
            std::string detail;
            if (r.count > 1u) {
                detail = "(x" + std::to_string(r.count) + ")";
            }
            trapLogCache_.push_back({r.pc, r.trap, trapName(r.trap), std::move(detail), r.count, r.seq});
        }
        trapLogDirty_ = false;
    }
    return trapLogCache_;
}

void Toolbox::clearTrapLog() {
    rawTrapHead_ = 0;
    rawTrapCount_ = 0;
    trapSeq_ = 0;
    lastActiveTrapPC_ = 0;
    lastActiveTrapOp_ = 0;
    trapLogCache_.clear();
    trapLogDirty_ = false;
}

const char* Toolbox::trapName(uint16_t op) {
    // OS Traps (bit 11 == 0): mask modifier bits (9=clear, 10=sys, 8=a0/auto)
    if ((op & 0x0800) == 0) {
        switch (op & 0xF0FFu) {
            case 0xA000: return "_Open";
            case 0xA001: return "_Close";
            case 0xA002: return "_Read";
            case 0xA003: return "_Write";
            case 0xA004: return "_Control";
            case 0xA005: return "_Status";
            case 0xA007: return "_GetVInfo";
            case 0xA008: return "_Create";
            case 0xA009: return "_Delete";
            case 0xA00A: return "_OpenRF";
            case 0xA00B: return "_Rename";
            case 0xA00C: return "_GetFileInfo";
            case 0xA00D: return "_SetFileInfo";
            case 0xA00E: return "_UnmountVol";
            case 0xA00F: return "_MountVol";
            case 0xA010: return "_Allocate";
            case 0xA011: return "_GetEOF";
            case 0xA012: return "_SetEOF";
            case 0xA013: return "_FlushVol";
            case 0xA014: return "_GetVol";
            case 0xA015: return "_SetVol";
            case 0xA016: return "_FInitQueue";
            case 0xA017: return "_Eject";
            case 0xA018: return "_GetFPos";
            case 0xA019: return "_InitZone";
            case 0xA01A: return "_GetZone";
            case 0xA01B: return "_SetZone";
            case 0xA01C: return "_FreeMem";
            case 0xA01D: return "_MaxMem";
            case 0xA01E: return "_NewPtr";
            case 0xA01F: return "_DisposPtr";
            case 0xA020: return "_SetPtrSize";
            case 0xA021: return "_GetPtrSize";
            case 0xA022: return "_NewHandle";
            case 0xA023: return "_DisposHandle";
            case 0xA024: return "_SetHandleSize";
            case 0xA025: return "_GetHandleSize";
            case 0xA027: return "_ReallocHandle";
            case 0xA028: return "_RecoverHandle";
            case 0xA029: return "_HLock";
            case 0xA02A: return "_HUnlock";
            case 0xA02B: return "_EmptyHandle";
            case 0xA02C: return "_InitApplZone";
            case 0xA02D: return "_SetApplLimit";
            case 0xA02E: return "_BlockMove";
            case 0xA02F: return "_PostEvent";
            case 0xA032: return "_FlushEvents";
            case 0xA033: return "_VInstall";
            case 0xA034: return "_VRemove";
            case 0xA06F: return "_SlotVInstall";
            case 0xA070: return "_SlotVRemove";
            case 0xA08A: return "_SleepQInstall/Remove";
            case 0xA09E: return "_PowerDispatch";
            case 0xA036: return "_MoreMasters";
            case 0xA039: return "_ReadDateTime";
            case 0xA03B: return "_Delay";
            case 0xA03C: return "_CmpString";
            case 0xA040: return "_ResrvMem";
            case 0xA044: return "_SetFPos";
            case 0xA046: return "_GetTrapAddress";
            case 0xA047: return "_SetTrapAddress";
            case 0xA049: return "_HPurge";
            case 0xA04A: return "_HNoPurge";
            case 0xA04C: return "_CompactMem";
            case 0xA04D: return "_PurgeMem";
            case 0xA050: return "_RelString";
            case 0xA051: return "_ReadXPRam";
            case 0xA052: return "_WriteXPRam";
            case 0xA054: return "_UprString";
            case 0xA055: return "_StripAddress";
            case 0xA058: return (op & 0x0400) ? "_InsXTime" : "_InsTime";
            case 0xA059: return "_RmvTime";
            case 0xA05A: return "_PrimeTime";
            case 0xA05C: return "_MemoryDispatch";
            case 0xA05D: return "_SwapMMUMode";
            case 0xA05E: return "_NMInstall";
            case 0xA05F: return "_NMRemove";
            case 0xA060: return "_HFSDispatch";
            case 0xA061: return "_MaxBlock";
            case 0xA062: return "_PurgeSpace";
            case 0xA063: return "_MaxApplZone";
            case 0xA064: return "_MoveHHi";
            case 0xA065: return "_StackSpace";
            case 0xA066: return "_NewEmptyHandle";
            case 0xA069: return "_HGetState";
            case 0xA06A: return "_HSetState";
            case 0xA06E: return "_SlotManager";
            case 0xA085: return "_PMgrOp";
            case 0xA090: return "_SysEnvirons";
            case 0xA092: return "_NSetTrapAddress";
            case 0xA093: return (op == 0xA193) ? "_Microseconds" : "_NGetTrapAddress";
            case 0xA098: return "_HWPriv";
            case 0xA0AD: return "_Gestalt";
            default: break;
        }
    }
    switch (op) {
        // QuickDraw
        case 0xA850: return "_InitCursor";
        case 0xA851: return "_SetCursor";
        case 0xA852: return "_HideCursor";
        case 0xA853: return "_ShowCursor";
        case 0xA854:
        case 0xA855: return "_ShieldCursor";
        case 0xA856: return "_ObscureCursor";
        case 0xA861: return "_Random";
        case 0xA862: return "_ForeColor";
        case 0xA863: return "_BackColor";
        case 0xA865: return "_GetPixel";
        case 0xA82A: return "_ComponentDispatch";
        case 0xA82E: return "_Pack12";
        case 0xA834: return "_SetFScaleDisable";
        case 0xA836: return "_GetMaskTable";
        case 0xA837: return "_MeasureText";
        case 0xA838: return "_CalcMask";
        case 0xA87E: return "_AddPt";
        case 0xA87F: return "_SubPt";
        case 0xA8AC: return "_Pt2Rect";
        case 0xA8CF: return "_PackBits";
        case 0xA8D0: return "_UnpackBits";
        case 0xA8FF: return "_GetFName";
        case 0xA909: return "_CalcVis";
        case 0xA90A: return "_CalcVBehind";
        case 0xA90C: return "_PaintOne";
        case 0xA90D: return "_PaintBehind";
        case 0xA948: return "_CalcMenuSize";
        case 0xA9B7: return "_CloseDeskAcc";
        case 0xA9E0: return "_Munger";
        case 0xAA14: return "_RGBForeColor";
        case 0xAA15: return "_RGBBackColor";
        case 0xA86E: return "_InitGraf";
        case 0xA86F: return "_OpenPort";
        case 0xA86D: return "_InitPort";
        case 0xA87D: return "_ClosePort";
        case 0xA873: return "_SetPort";
        case 0xA874: return "_GetPort";
        case 0xA875: return "_SetPortBits";
        case 0xA876: return "_PortSize";
        case 0xA877: return "_MovePortTo";
        case 0xA878: return "_SetOrigin";
        case 0xA879: return "_SetClip";
        case 0xA87A: return "_GetClip";
        case 0xA87B: return "_ClipRect";
        case 0xA87C: return "_BackPat";
        case 0xA883: return "_DrawChar";
        case 0xA884: return "_DrawString";
        case 0xA885: return "_DrawText";
        case 0xA886: return "_TextWidth";
        case 0xA887: return "_TextFont";
        case 0xA888: return "_TextFace";
        case 0xA889: return "_TextMode";
        case 0xA88A: return "_TextSize";
        case 0xA88B: return "_GetFontInfo";
        case 0xA88C: return "_StringWidth";
        case 0xA88D: return "_CharWidth";
        case 0xA891: return "_LineTo";
        case 0xA892: return "_Line";
        case 0xA893: return "_MoveTo";
        case 0xA894: return "_Move";
        case 0xA896: return "_HidePen";
        case 0xA897: return "_ShowPen";
        case 0xA898: return "_GetPenState";
        case 0xA899: return "_SetPenState";
        case 0xA89A: return "_GetPen";
        case 0xA89B: return "_PenSize";
        case 0xA89C: return "_PenMode";
        case 0xA89D: return "_PenPat";
        case 0xA89E: return "_PenNormal";
        case 0xA8A1: return "_FrameRect";
        case 0xA8A2: return "_PaintRect";
        case 0xA8A3: return "_EraseRect";
        case 0xA8A4: return "_InvertRect";
        case 0xA8A5: return "_FillRect";
        case 0xA8A7: return "_SetRect";
        case 0xA8A8: return "_OffsetRect";
        case 0xA8A9: return "_InsetRect";
        case 0xA8AA: return "_SectRect";
        case 0xA8AB: return "_UnionRect";
        case 0xA8AD: return "_PtInRect";
        case 0xA8AE: return "_EmptyRect";
        case 0xA8A6: return "_EqualRect";
        case 0xA8B0: return "_FrameRoundRect";
        case 0xA8B1: return "_PaintRoundRect";
        case 0xA8B2: return "_EraseRoundRect";
        case 0xA8B3: return "_InvertRoundRect";
        case 0xA8B4: return "_FillRoundRect";
        case 0xA8B7: return "_FrameOval";
        case 0xA8B8: return "_PaintOval";
        case 0xA8B9: return "_EraseOval";
        case 0xA8BA: return "_InvertOval";
        case 0xA8BB: return "_FillOval";
        case 0xA8D8: return "_NewRgn";
        case 0xA8D9: return "_DisposRgn";
        case 0xA8DA: return "_OpenRgn";
        case 0xA8DB: return "_CloseRgn";
        case 0xA8DD: return "_SetEmptyRgn";
        case 0xA8DE: return "_SetRectRgn";
        case 0xA8DF: return "_RectRgn";
        case 0xA8DC: return "_CopyRgn";
        case 0xA8E0: return "_OffsetRgn";
        case 0xA8E1: return "_InsetRgn";
        case 0xA8E2: return "_EmptyRgn";
        case 0xA8E3: return "_EqualRgn";
        case 0xA8E4: return "_SectRgn";
        case 0xA8E5: return "_UnionRgn";
        case 0xA8E6: return "_DiffRgn";
        case 0xA8E7: return "_XorRgn";
        case 0xA8E8: return "_PtInRgn";
        case 0xA8E9: return "_RectInRgn";
        case 0xA8EA: return "_SetStdProcs";
        case 0xA8F9: return "_MapPt";
        case 0xA8FA: return "_MapRect";
        case 0xA8FB: return "_MapRgn";
        case 0xA8FC: return "_MapPoly";
        case 0xA8FD: return "_PrGlue";
        case 0xA816: return "_Pack8";
        case 0xA817: return "_CopyMask";
        case 0xA81B: return "_HCreateResFile";
        case 0xA823: return "_AliasDispatch";
        case 0xA830: return "_Pack14 (HelpMgr)";
        case 0xA831: return "_PictUtilDispatch";
        case 0xA895: return "_ShutDown";
        case 0xA83D: return "_TEDispatch";
        case 0xA83E: return "_TEStyleNew";
        case 0xA83F: return "_Long2Fix";
        case 0xA840: return "_Fix2Long";
        case 0xA866: return "_StuffHex";
        case 0xA86A: return "_HiWord";
        case 0xA86B: return "_LoWord";
        case 0xA880: return "_SetPt";
        case 0xA881: return "_EqualPt";
        case 0xA8B5: return "_ScriptUtil";
        case 0xA8D2: return "_FrameRgn";
        case 0xA8D3: return "_PaintRgn";
        case 0xA8D4: return "_EraseRgn";
        case 0xA8D6: return "_FillRgn";
        case 0xA8D7: return "_InvertRgn";
        case 0xA900: return "_GetFNum";
        case 0xA901: return "_FMSwapFont";
        case 0xA902: return "_RealFont";
        case 0xA905: return "_DragGrayRgn";
        case 0xA908: return "_ShowHide";
        case 0xA921: return "_SendBehind";
        case 0xA9AD: return "_RmveResource";
        case 0xA9B0: return "_WriteResource";
        case 0xA9B1: return "_CreateResFile";
        case 0xA9B6: return "_SystemEdit";
        case 0xA9C4: return "_OpenRFPerm";
        case 0xA9E7: return "_Pack0";
        case 0xA9EA: return "_Pack3";
        case 0xA9EB: return "_Pack4";
        case 0xA9EC: return "_Pack5";
        case 0xAA18: return "_GetCTable";
        case 0xAA33: return "_Color2Index";
        case 0xAA34: return "_Index2Color";
        case 0xAA39: return "_MakeITable";
        case 0xAA3F: return "_SetEntries";
        case 0xAA40: return "_QDError";
        case 0xAA51: return "_CopyDeepMask";
        case 0xAA80: return "_GetColor";
        case 0xAAA2: return "_PaletteDispatch";
        case 0xA800: return "_SoundDispatch";
        case 0xA8EC: return "_CopyBits";
        case 0xA8EF: return "_ScrollRect";
        case 0xA8F2: return "_PicComment";
        case 0xA8F3: return "_OpenPicture";
        case 0xA8F4: return "_ClosePicture";
        case 0xA8F5: return "_KillPicture";
        case 0xA8F6: return "_DrawPicture";
        case 0xA8F7: return "_DrawPoly";
        case 0xAE00: return "_WebNavigate";
        case 0xAE01: return "_WebRender";
        case 0xAE02: return "_WebClick";
        case 0xAE03: return "_WebScroll";
        case 0xAE04: return "_WebGetURL";
        case 0xAE05: return "_WebToggleJS";
        case 0xAE06: return "_WebGetStatus";
        case 0xAE07: return "_WebKey";
        case 0xAE08: return "_WebPoll";
        case 0xAE09: return "_WebSelectAll";
        case 0xAE0A: return "_WebCopy";
        case 0xAE0B: return "_WebDrawUrlBar";
        case 0xAE0C: return "_WebFocusUrlBar";
        case 0xAE0D: return "_WebUrlKey";
        case 0xAE0E: return "_WebPaste";
        case 0xAE0F: return "_WebToggleReader";
        case 0xAA00: return "_OpenCPort";
        case 0xAA01: return "_InitCPort";
        case 0xAA02: return "_CloseCPort";
        case 0xAA03: return "_NewPixMap";
        case 0xAA04: return "_DisposPixMap";
        case 0xAA05: return "_CopyPixMap";
        case 0xAA06: return "_SetCPortPix";
        case 0xAA27: return "_GetMaxDevice";
        case 0xAA29: return "_GetDeviceList";
        case 0xAA2A: return "_GetMainDevice";
        case 0xAA2B: return "_GetNextDevice";
        case 0xAA2C: return "_TestDeviceAttribute";
        case 0xAA2D: return "_SetDeviceAttribute";
        case 0xAA2E: return "_InitGDevice";
        case 0xAA2F: return "_NewGDevice";
        case 0xAA30: return "_DisposGDevice";
        case 0xAA31: return "_SetGDevice";
        case 0xAA32: return "_GetGDevice";
        case 0xAA42: return "_GetCTable";
        case 0xAA45: return "_NewCWindow";
        case 0xAA46: return "_GetNewCWindow";
        case 0xAA48: return "_GetCWMgrPort";
        case 0xAA90: return "_InitPalettes";
        case 0xAA91: return "_NewPalette";
        case 0xAA92: return "_GetNewPalette";
        case 0xAA93: return "_DisposePalette";
        case 0xAA94: return "_ActivatePalette";
        case 0xAA95: return "_SetPalette";
        case 0xAA96: return "_GetPalette";
        case 0xAA97: return "_PmForeColor";
        case 0xAA98: return "_PmBackColor";
        case 0xAA99: return "_AnimateEntry";
        case 0xAA9A: return "_AnimatePalette";
        case 0xAA9B: return "_GetEntryColor";
        case 0xAA9C: return "_SetEntryColor";
        case 0xAA9D: return "_GetEntryUsage";
        case 0xAA9E: return "_SetEntryUsage";
        case 0xAA9F: return "_CTab2Palette";
        case 0xAAA0: return "_Palette2CTab";
        case 0xAAA1: return "_CopyPalette";
        case 0xAB1D: return "_QDExtensions";
        case 0xA88F: return "_OSDispatch";
        case 0xA801: return "_SndDisposeChannel";
        case 0xA802: return "_SndAddModifier";
        case 0xA803: return "_SndDoImmediate";
        case 0xA804: return "_SndDoCommand";
        case 0xA805: return "_SndPlay";
        case 0xA806: return "_SndControl";
        case 0xA807: return "_SndNewChannel";
        case 0xA146: case 0xA346: case 0xA746: return "_GetTrapAddress";
        case 0xA193: case 0xA393: case 0xA593: case 0xA793: return "_NGetTrapAddress";
        case 0xA870: return "_LocalToGlobal";
        case 0xA871: return "_GlobalToLocal";
        // Fonts
        case 0xA8FE: return "_InitFonts";
        // Windows
        case 0xA912: return "_InitWindows";
        case 0xA913: return "_NewWindow";
        case 0xA9BD: return "_GetNewWindow";
        case 0xA914: return "_DisposWindow";
        case 0xA92D: return "_CloseWindow";
        case 0xA915: return "_ShowWindow";
        case 0xA916: return "_HideWindow";
        case 0xA91A: return "_SetWTitle";
        case 0xA919: return "_GetWTitle";
        case 0xA91F: return "_SelectWindow";
        case 0xA920: return "_BringToFront";
        case 0xA924: return "_FrontWindow";
        case 0xA925: return "_DragWindow";
        case 0xA91B: return "_MoveWindow";
        case 0xA91D: return "_SizeWindow";
        case 0xA92B: return "_GrowWindow";
        case 0xA92C: return "_FindWindow";
        case 0xA922: return "_BeginUpdate";
        case 0xA923: return "_EndUpdate";
        case 0xA928: return "_InvalRect";
        case 0xA92A: return "_ValidRect";
        case 0xA904: return "_DrawGrowIcon";
        case 0xA91C: return "_HiliteWindow";
        case 0xA91E: return "_TrackGoAway";
        case 0xA910: return "_GetWMgrPort";
        // Menus
        case 0xA930: return "_InitMenus";
        case 0xA931: return "_NewMenu";
        case 0xA9BF: return "_GetMenu";
        case 0xA932: return "_DisposMenu";
        case 0xA933: return "_AppendMenu";
        case 0xA934: return "_ClearMenuBar";
        case 0xA935: return "_InsertMenu";
        case 0xA936: return "_DeleteMenu";
        case 0xA937: return "_DrawMenuBar";
        case 0xA938: return "_HiliteMenu";
        case 0xA939: return "_EnableItem";
        case 0xA93A: return "_DisableItem";
        case 0xA93D: return "_MenuSelect";
        case 0xA93E: return "_MenuKey";
        case 0xA945: return "_CheckItem";
        case 0xA949: return "_GetMHandle";
        case 0xA94D: return "_AddResMenu";
        case 0xA950: return "_CountMItems";
        // Events
        case 0xA970: return "_GetNextEvent";
        case 0xA971: return "_EventAvail";
        case 0xA972: return "_GetMouse";
        case 0xA973: return "_StillDown";
        case 0xA974: return "_Button";
        case 0xA975: return "_TickCount";
        case 0xA976: return "_GetKeys";
        case 0xA977: return "_WaitMouseUp";
        case 0xA860: return "_WaitNextEvent";
        case 0xA9B3: return "_SystemClick";
        case 0xA9B4: return "_SystemTask";
        case 0xA9B2: return "_SystemEvent";
        // Controls & Dialogs
        case 0xA953: return "_UpdtControl";
        case 0xA954: return "_NewControl";
        case 0xA955: return "_DisposControl";
        case 0xA956: return "_KillControls";
        case 0xA957: return "_ShowControl";
        case 0xA958: return "_HideControl";
        case 0xA959: return "_MoveControl";
        case 0xA95A: return "_GetCRefCon";
        case 0xA95B: return "_SetCRefCon";
        case 0xA95C: return "_SizeControl";
        case 0xA95D: return "_HiliteControl";
        case 0xA95E: return "_GetCTitle";
        case 0xA95F: return "_SetCTitle";
        case 0xA960: return "_GetCtlValue";
        case 0xA961: return "_GetCtlMin";
        case 0xA962: return "_GetCtlMax";
        case 0xA963: return "_SetCtlValue";
        case 0xA964: return "_SetCtlMin";
        case 0xA965: return "_SetCtlMax";
        case 0xA966: return "_TestControl";
        case 0xA967: return "_DragControl";
        case 0xA968: return "_TrackControl";
        case 0xA969: return "_DrawControls";
        case 0xA96A: return "_GetCtlAction";
        case 0xA96B: return "_SetCtlAction";
        case 0xA96C: return "_FindControl";
        case 0xA9BE: return "_GetNewControl";
        case 0xA978: return "_UpdtDialog";
        case 0xA979: return "_CouldDialog";
        case 0xA97A: return "_FreeDialog";
        case 0xA97B: return "_InitDialogs";
        case 0xA97D: return "_NewDialog";
        case 0xAA4B: return "_NewCDialog";
        case 0xA97C: return "_GetNewDialog";
        case 0xA97E: return "_SelIText";
        case 0xA97F: return "_IsDialogEvent";
        case 0xA980: return "_DialogSelect";
        case 0xA981: return "_DrawDialog";
        case 0xA982: return "_CloseDialog";
        case 0xA983: return "_DisposDialog";
        case 0xA984: return "_FindDItem";
        case 0xA985: return "_Alert";
        case 0xA986: return "_StopAlert";
        case 0xA987: return "_NoteAlert";
        case 0xA988: return "_CautionAlert";
        case 0xA989: return "_CouldAlert";
        case 0xA98A: return "_FreeAlert";
        case 0xA98B: return "_ParamText";
        case 0xA98C: return "_ErrorSound";
        case 0xA98D: return "_GetDItem";
        case 0xA98E: return "_SetDItem";
        case 0xA98F: return "_SetIText";
        case 0xA990: return "_GetIText";
        case 0xA991: return "_ModalDialog";
        case 0xA827: return "_HideDItem";
        case 0xA828: return "_ShowDItem";
        // TextEdit
        case 0xA9CB: return "_TEGetText";
        case 0xA9CC: return "_TEInit";
        case 0xA9CD: return "_TEDispose";
        case 0xA9CE: return "_TextBox";
        case 0xA9CF: return "_TESetText";
        case 0xA9D0: return "_TECalText";
        case 0xA9D1: return "_TESetSelect";
        case 0xA9D2: return "_TENew";
        case 0xA9D3: return "_TEUpdate";
        case 0xA9D4: return "_TEClick";
        case 0xA9D5: return "_TECopy";
        case 0xA9D6: return "_TECut";
        case 0xA9D7: return "_TEDelete";
        case 0xA9D8: return "_TEActivate";
        case 0xA9D9: return "_TEDeactivate";
        case 0xA9DA: return "_TEIdle";
        case 0xA9DB: return "_TEPaste";
        case 0xA9DC: return "_TEKey";
        case 0xA9DD: return "_TEScroll";
        case 0xA9DE: return "_TEInsert";
        case 0xA9DF: return "_TESetJust";
        // Resources & Segment Loader
        case 0xA992: return "_DetachResource";
        case 0xA994: return "_CurResFile";
        case 0xA997: return "_OpenResFile";
        case 0xA998: return "_UseResFile";
        case 0xA999: return "_UpdateResFile";
        case 0xA99A: return "_CloseResFile";
        case 0xA99B: return "_SetResLoad";
        case 0xA99C: return "_CountResources";
        case 0xA99D: return "_GetIndResource";
        case 0xA9A0: return "_GetResource";
        case 0xA81F: return "_Get1Resource";
        case 0xA9A1: return "_GetNamedResource";
        case 0xA820: return "_Get1NamedResource";
        case 0xA9A2: return "_LoadResource";
        case 0xA9A3: return "_ReleaseResource";
        case 0xA9A4: return "_HomeResFile";
        case 0xA9A5: return "_SizeResource";
        case 0xA9A6: return "_GetResAttrs";
        case 0xA9A7: return "_SetResAttrs";
        case 0xA9A8: return "_GetResInfo";
        case 0xA9A9: return "_SetResInfo";
        case 0xA9AA: return "_ChangedResource";
        case 0xA9AB: return "_AddResource";
        case 0xA9AC: return "_RmveResource";
        case 0xA9AF: return "_ResError";
        case 0xA9B8: return "_GetPattern";
        case 0xA9B9: return "_GetCursor";
        case 0xA9BA: return "_GetString";
        case 0xA9BB: return "_GetIcon";
        case 0xA9BC: return "_GetPicture";
        case 0xA9C1: return "_UniqueID";
        case 0xA80D: return "_Count1Resources";
        case 0xA80E: return "_Get1IndResource";
        case 0xA810: return "_Unique1ID";
        case 0xA81A: return "_HOpenResFile";
        case 0xA9F0: return "_LoadSeg";
        case 0xA9F1: return "_UnloadSeg";
        case 0xA9F4: return "_ExitToShell";
        case 0xA9F5: return "_GetAppParms";
        case 0xA9F6: return "_GetResFileAttrs";
        case 0xA9F7: return "_SetResFileAttrs";
        case 0xA9FA: return "_UnloadScrap";
        case 0xA9FB: return "_LoadScrap";
        // Utilities / Sound / Packs
        case 0xA96E: return "_Dequeue";
        case 0xA96F: return "_Enqueue";
        case 0xA9C2: return "_SysEdit";
        case 0xA9C6: return "_Secs2Date";
        case 0xA9C7: return "_Date2Secs";
        case 0xA9C8: return "_SysBeep";
        case 0xA9C9: return "_SysError";
        case 0xA9E1: return "_HandToHand";
        case 0xA9E2: return "_PtrToXHand";
        case 0xA9E3: return "_PtrToHand";
        case 0xA9E4: return "_HandAndHand";
        case 0xA9EE: return "_Pack7 (NumToString)";
        case 0xA9EF: return "_PtrAndHand";
        case 0xA9F9: return "_InfoScrap";
        case 0xA9FC: return "_ZeroScrap";
        case 0xA9FD: return "_GetScrap";
        case 0xA9FE: return "_PutScrap";
        case 0xA9FF: case 0xABFF: return "_DebugStr";
        case 0xAA0E: return "_FillCRect";
        case 0xAA28: return "_GetCTSeed";
        case 0xAA35: return "_InvertColor";
        case 0xAA36: return "_RealColor";
        case 0xAA49: return "_SaveEntries";
        case 0xAA4A: return "_RestoreEntries";
        case 0xAA52: return "_HighLevelFSDispatch";
        case 0xA80B: return "_PopUpMenuSelect";
        case 0xA813: return "_TEAutoView";
        case 0xA826: return "_InsertMenuItem";
        case 0xA83A: return "_ZoomWindow";
        case 0xA83B: return "_TrackBox";
        case 0xA942: return "_SetItmStyle";
        case 0xA94A:
        case 0xA94B: return "_PlotIcon";
        case 0xA94C: return "_FlashMenuBar";
        case 0xA952: return "_DeleteMenuItem";
        case 0xA82D: return "_EditionMgr";
        case 0xA9ED: return "_Pack6 (IntlUtils)";
        case 0xA08B: return "_CommToolboxDispatch";
        case 0xAA54: return "_TSMDispatch";
        case 0xAAAA: return "_MovieToolbox";
        case 0xABC9: return "_IconDispatch";
        case 0xABEB: return "_DisplayDispatch";
        case 0xABED: return "_DragDispatch";
        case 0xABF2: return "_ThreadDispatch";
        default:     return "_UnknownTrap";
    }
}

void Toolbox::initGrafPortStruct(uint32_t portPtr, const MacRect& bounds, const MacRect& portRect, bool isColor) {
    uint32_t cleanPort = portPtr & 0x00FFFFFFu;
    if (isColor) {
        classicGrafPorts_.erase(cleanPort);
        colorQD_.initCGrafPort(portPtr, bounds, portRect);
        return;
    }
    classicGrafPorts_.insert(cleanPort);
    mem_.zeroBytes(portPtr, 108);
    // Classic GrafPort: portBits at +2: baseAddr(4), rowBytes(2), bounds(8)
    mem_.write32(portPtr + 2, mem_.screenBase());
    mem_.write16(portPtr + 6, static_cast<uint16_t>(mem_.screenRowBytes()));
    mem_.writeRect(portPtr + 8, bounds);
    // portRect at +16
    mem_.writeRect(portPtr + 16, portRect);
    // visRgn (+24) and clipRgn (+28)
    uint32_t visRgn  = createRectRegion(portRect);
    uint32_t clipRgn = createRectRegion({-32000, -32000, 32000, 32000});
    mem_.write32(portPtr + 24, visRgn);
    mem_.write32(portPtr + 28, clipRgn);
    // bkPat (+32) = white, fillPat (+40) = black, pnPat (+58) = black
    mem_.writeBytes(portPtr + 32, QuickDraw::PAT_WHITE.data(), 8);
    mem_.writeBytes(portPtr + 40, QuickDraw::PAT_BLACK.data(), 8);
    mem_.writeBytes(portPtr + 58, QuickDraw::PAT_BLACK.data(), 8);
    // pnSize (+52) = (1,1), pnMode (+56) = patCopy(8)
    mem_.write16(portPtr + 52, 1);
    mem_.write16(portPtr + 54, 1);
    mem_.write16(portPtr + 56, patCopy);
    // txFont (+68) = Chicago, txMode (+72) = srcOr, txSize (+74) = 12
    mem_.write16(portPtr + 68, FONT_CHICAGO);
    mem_.write16(portPtr + 72, srcOr);
    mem_.write16(portPtr + 74, 12);
    // Classic QuickDraw fgColor (+76) = blackColor (33), bkColor (+80) = whiteColor (30)
    mem_.write32(portPtr + 76, 33u);
    mem_.write32(portPtr + 80, 30u);
}

void Toolbox::syncQuickDrawFromPort(uint32_t portPtr) {
    if (!portPtr) return;
    colorQD_.syncQuickDrawFromPort(portPtr);
    uint32_t cleanPort = portPtr & 0x00FFFFFFu;
    if (!colorQD_.isColorPort(portPtr)) {
        // Restore classic B&W GrafPort foreground/background colors from +76/+80 (default black/white).
        int32_t fgId = static_cast<int32_t>(mem_.read32(portPtr + 76));
        int32_t bkId = static_cast<int32_t>(mem_.read32(portPtr + 80));
        qd_.setForeColor(fgId ? QuickDraw::quickDrawOldColor(fgId) : RGBColor{0, 0, 0});
        qd_.setBackColor(bkId ? QuickDraw::quickDrawOldColor(bkId) : RGBColor{255, 255, 255});
    } else if (classicGrafPorts_.count(cleanPort)) {
        // Classic B&W GrafPort temporarily borrowing a CGrafPort's PixMap via _SetPortBits:
        // Never misread bkPat/fillPat (+36..+46) or old bkColor=30 (+80 = hot magenta!) as CGrafPort colors!
        qd_.setForeColor({0, 0, 0});
        qd_.setBackColor({255, 255, 255});
    }
}

void Toolbox::syncPortFromQuickDraw(uint32_t portPtr) {
    if (!portPtr) return;
    colorQD_.syncPortFromQuickDraw(portPtr);
}

uint32_t Toolbox::createRectRegion(const MacRect& r) {
    uint32_t h = mem_.newHandle(10, true);
    if (h) setRegionRect(h, r);
    return h;
}

void Toolbox::setRegionRect(uint32_t rgnHandle, const MacRect& r) {
    uint32_t p = mem_.derefHandle(rgnHandle);
    if (!p) return;
    mem_.write16(p + 0, 10); // rgnSize = 10 (rectangular region)
    mem_.writeRect(p + 2, r);
}

MacRect Toolbox::regionToRect(uint32_t rgnHandle) const {
    uint32_t p = mem_.derefHandle(rgnHandle);
    if (!p) return {0, 0, static_cast<int16_t>(mem_.screenHeight()), static_cast<int16_t>(mem_.screenWidth())};
    return mem_.readRect(p + 2);
}

HLEWindow* Toolbox::findWindowByPtr(uint32_t ptr) {
    ptr &= 0x00FFFFFFu;
    for (auto& w : windows_) {
        if (w.ptr == ptr) return &w;
    }
    return nullptr;
}

HLEWindow* Toolbox::frontWindow() {
    for (auto it = windows_.rbegin(); it != windows_.rend(); ++it) {
        if (it->visible) return &(*it);
    }
    return nullptr;
}

const ResourceEntry* Toolbox::findAppResource(uint32_t type, int16_t id) const {
    const ResourceFork* rf = vfs_.appResourceFork();
    return rf ? rf->find(type, id) : nullptr;
}

uint32_t Toolbox::finalizeLoadedCodeSegment(int16_t segID, uint32_t codeHandle) {
    if (!codeHandle) return 0;
    mem_.hLock(codeHandle);
    uint32_t ptr = mem_.derefHandle(codeHandle);
    uint32_t sz  = mem_.getHandleSize(codeHandle);
    if (!ptr || sz < 4) return 0;

    // Detect System 7 dcmp-compressed CODE resource (magic 0xA89F6572)
    if (sz >= 12 && mem_.read32(ptr) == 0xA89F6572u) {
        cpu_.lastError = "CODE " + std::to_string(segID) + " uses System 7 dcmp resource compression";
        return 0;
    }

    // Standard Classic Mac CODE segment has a 4-byte header; far-model starts with 0xFFFF (40-byte header)
    uint32_t hdrLen = (sz >= 40 && mem_.read16(ptr) == 0xFFFFu) ? 40u : 4u;
    uint32_t codeAddr = (ptr + hdrLen) & 0x00FFFFFFu;
    loadedSegments_[segID] = codeAddr;
    loadedSegHandles_[segID] = codeHandle & 0x00FFFFFFu;

    // Patch jump table entries referencing this segID (both standard & 32-bit far-model formats)
    if (jtAddr_ && jtSize_ >= 8) {
        for (uint32_t off = 0; off + 8 <= jtSize_; off += 8) {
            uint32_t eAddr = jtAddr_ + off;
            uint16_t w0 = mem_.read16(eAddr + 0);
            uint16_t w1 = mem_.read16(eAddr + 2);
            uint16_t w2 = mem_.read16(eAddr + 4);
            uint16_t w3 = mem_.read16(eAddr + 6);
            if (w1 == 0x3F3C && w3 == 0xA9F0 && static_cast<int16_t>(w2) == segID) {
                uint32_t target = codeAddr + w0;
                mem_.write16(eAddr + 0, static_cast<uint16_t>(segID));
                mem_.write16(eAddr + 2, 0x4EF9); // JMP xxx.L
                mem_.write32(eAddr + 4, target);
            } else if (w1 == 0xA9F0 && static_cast<int16_t>(w0) == segID) {
                // Far-model JT entry: [segID:2] [0xA9F0] [entryOffset:4]
                uint32_t entryOff32 = (static_cast<uint32_t>(w2) << 16) | w3;
                uint32_t target = codeAddr + entryOff32;
                mem_.write16(eAddr + 0, static_cast<uint16_t>(segID));
                mem_.write16(eAddr + 2, 0x4EF9); // JMP xxx.L
                mem_.write32(eAddr + 4, target);
            }
        }
    }
    return codeAddr;
}

uint32_t Toolbox::loadCodeSegment(int16_t segID) {
    auto it = loadedSegments_.find(segID);
    if (it != loadedSegments_.end()) return it->second;

    // Authentic Mac OS behavior: load via Resource Manager handle so THINK C 'CREL'
    // relocations or in-place CODE patches applied before _LoadSeg are preserved!
    uint32_t h = vfs_.loadResourceHandle(mem_, fourCC("CODE"), segID, false, true);
    if (!h) return 0;
    return finalizeLoadedCodeSegment(segID, h);
}

bool Toolbox::launchApplication(const std::string& appName, const ResourceFork& rsrc, std::string& errorMsg,
                                const MountedVolume* volume, const std::vector<uint8_t>& dataFork, uint32_t creator) {
    const ResourceEntry* code0 = rsrc.find(fourCC("CODE"), 0);
    if (!code0 || code0->data.size() < 16) {
        errorMsg = "Application has no valid CODE 0 resource.";
        return false;
    }

    stopApplication();

    // Inspect hidden 'HRES' capability header: keep Hi-Res (1024x684) if present;
    // activate Mac II 640x480 8-bit Color QuickDraw mode for Color QD apps ('clut'/'pltt'/'SIZE'/--640x480);
    // otherwise automatically fall back to Classic 512x342 for legacy apps (restoring on exit)!
    HiResHeader hres{};
    bool hasHres = HiResHeader::detectInResourceFork(rsrc, hres) &&
                   ((hres.flags & HiResHeader::FLAG_SUPPORTS_HIRES) != 0);
    appHasHiResHeader_ = hasHres;
    savedDesktopHiRes_ = qd_.hiResMode();

    bool wantsColor640 = !hasHres && qd_.colorMode() && (
        force640x480_ ||
        !rsrc.listType(fourCC("clut")).empty() ||
        !rsrc.listType(fourCC("pltt")).empty() ||
        !rsrc.listType(fourCC("SIZE")).empty()
    );
    if (wantsColor640) {
        colorQD640Active_ = true;
        resolutionFallbackActive_ = false;
        mem_.setDisplayMode(640, 480, 8);
        qd_.syncResolution();
        qd_.clearScreen(false);
    } else if (!hasHres && qd_.hiResMode()) {
        colorQD640Active_ = false;
        resolutionFallbackActive_ = true;
        qd_.setHiResMode(false);
    } else {
        colorQD640Active_ = false;
        resolutionFallbackActive_ = false;
    }

    mem_.resetAppHeap();
    cpu_.reset();
    sane_.reset();
    colorQD_.reset();
    clearTrapLog();
    breakOnEventHit_ = false;
    resLoadEnabled_ = true;
    mem_.write8(0x0A5Eu, 0xFFu); // ResLoad = true
    hasCustomCursor_ = false;
    cursorHidden_ = false;
    cursorHideLevel_ = 0;
    cursorHiddenConsecutiveFrames_ = 0;
    prOpen_ = false;
    prDocOpen_ = false;
    prErr_ = 0;
    prActivePort_ = 0;
    prSavedPort_ = 0;
    prOwnedPort_ = false;
    prPagesOpened_ = 0;
    prPagesClosed_ = 0;
    initBuiltinComponents();
    keyMap_.fill(0);
    mem_.zeroBytes(lm::KeyMap, 16);

    // Strip folder prefix (e.g. "DinoPark-Tycoon-01/DinoPark Tycoon" -> "DinoPark Tycoon") for CurApName
    std::string baseName = appName;
    if (size_t slash = baseName.find_last_of("/:"); slash != std::string::npos && slash + 1 < baseName.size()) {
        baseName = baseName.substr(slash + 1);
    }
    appName_ = baseName;
    mem_.writePString(lm::CurApName, appName_, 31);

    // Initialize Virtual HFS + Multi-File Resource Manager (registers app as APP_RES_REFNUM=2 + FCB)
    vfs_.initApplication(appName, rsrc, dataFork, creator);
    if (volume) {
        vfs_.mountVolume(*volume, MacVFS::APP_DIR_ID);
    }

    auto rd32 = [&](size_t o) -> uint32_t {
        return (static_cast<uint32_t>(code0->data[o]) << 24) |
               (static_cast<uint32_t>(code0->data[o+1]) << 16) |
               (static_cast<uint32_t>(code0->data[o+2]) << 8) |
                static_cast<uint32_t>(code0->data[o+3]);
    };

    uint32_t aboveA5 = rd32(0);
    uint32_t belowA5 = rd32(4);
    uint32_t jtSize  = rd32(8);
    uint32_t jtOff   = rd32(12);
    (void)aboveA5;

    // Authentic Macintosh Application Partition layout:
    //   [HEAP_BASE .. HEAP_END]   Application Heap
    //   [HEAP_END .. curStackBase] Stack (grows downward from CurStackBase = A5 - belowA5)
    //   [curStackBase .. A5)      Application Globals (exact size = belowA5)
    //   [A5 .. A5 + aboveA5)      A5 World (0(A5) = qdGlobalsPtr, +jtOff = Jump Table)
    uint32_t a5 = A5_DEFAULT;
    if (aboveA5 > 0x13000u && aboveA5 < 0x40000u) {
        a5 = (HIRES_SCREEN_BASE - aboveA5 - 0x100u) & ~3u;
    }
    uint32_t maxBelow = (a5 > HEAP_END + 0x8000u) ? (a5 - HEAP_END - 0x8000u) : 0x40000u;
    uint32_t clampedBelow = std::min<uint32_t>(belowA5, maxBelow);
    if (clampedBelow > 0) {
        mem_.zeroBytes(a5 - clampedBelow, clampedBelow);
    }
    // Critical: CurStackBase ($0908) MUST equal A5 - belowA5 so THINK C / MPW / CodeWarrior
    // 'DATA' #0 + 'ZERO' #0 startup unpackers looping from CurStackBase until A1 == A5 terminate cleanly!
    uint32_t curStackBase = a5 - clampedBelow;
    uint32_t stackTop = curStackBase & ~1u;
    jtAddr_ = a5 + jtOff;
    jtSize_ = std::min<uint32_t>(jtSize, static_cast<uint32_t>(code0->data.size() - 16));
    jtInitialBytes_.assign(code0->data.begin() + 16, code0->data.begin() + 16 + jtSize_);
    mem_.writeBytes(jtAddr_, code0->data.data() + 16, jtSize_);

    int16_t scrW = static_cast<int16_t>(mem_.screenWidth());
    int16_t scrH = static_cast<int16_t>(mem_.screenHeight());

    // Initialize Color QuickDraw Main GDevice, PixMap, CLUT, and 4-4-4 Inverse Table
    colorQD_.initMainDevice(scrW, scrH, colorQD640Active_ ? 8 : 1);
    mainGDeviceHandle_ = colorQD_.mainGDevice();
    mainPixMapHandle_  = colorQD_.mainPixMap();

    screenPort_ = mem_.newPtr(108, true);
    initGrafPortStruct(screenPort_, {0, 0, scrH, scrW}, {0, 0, scrH, scrW}, colorQD640Active_);
    currentPort_ = screenPort_;

    // Set essential low-memory globals for System 7 apps
    mem_.write16(lm::ROM85, qd_.colorMode() ? 0x3FFF : 0x7FFF);
    mem_.write16(lm::MBarHeight, 20);
    mem_.write32(0x02A6, HEAP_BASE);   // SysZone
    mem_.write8(0x0260, 7);            // SdVolume = 7 (full Mac speaker volume; MDRV #11 checks $0260!)
    mem_.write32(0x031A, 0x00FFFFFFu); // Lo3Bytes
    mem_.write16(0x0900, MacVFS::APP_RES_REFNUM); // CurApRefNum
    mem_.write16(0x0934, static_cast<uint16_t>(jtOff)); // CurJTOffset
    mem_.write16(0x0936, 0);           // CurPageOption
    mem_.write16(lm::SysMap, MacVFS::SYS_RES_REFNUM);   // SysMap (System Resource File = 1)
    mem_.write16(lm::CurMap, MacVFS::APP_RES_REFNUM);   // CurMap
    mem_.write32(0x0130, HEAP_END);    // ApplLimit
    mem_.write32(0x0114, HEAP_END);    // HeapEnd
    mem_.write32(0x08A4, mainGDeviceHandle_); // TheGDevice
    mem_.write32(0x08A8, mainGDeviceHandle_); // MainDevice
    mem_.write32(0x08A0, mainGDeviceHandle_); // DeviceList
    uint32_t grayRgnH = createRectRegion({20, 0, scrH, scrW}); // GrayRgn (desktop minus menu bar)
    mem_.write32(lm::GrayRgn, grayRgnH);
    uint32_t appParmH = mem_.newHandle(4, true); // AppParmHandle (0 Finder files)
    mem_.write32(0x0AEC, appParmH);

    // Preload ONLY the entry CODE segment referenced by JT entry 0 (usually CODE 1, or CODE 4 in
    // self-decrypting apps like Shufflepuck Café so CODE 1 remains unloaded until _GetResource is patched!)
    int16_t entrySegID = 1;
    if (jtSize_ >= 8) {
        uint16_t w0 = mem_.read16(jtAddr_ + 0);
        uint16_t w1 = mem_.read16(jtAddr_ + 2);
        uint16_t w2 = mem_.read16(jtAddr_ + 4);
        uint16_t w3 = mem_.read16(jtAddr_ + 6);
        if (w1 == 0x3F3C && w3 == 0xA9F0) entrySegID = static_cast<int16_t>(w2);
        else if (w1 == 0xA9F0) entrySegID = static_cast<int16_t>(w0);
    }
    uint32_t entrySeg = loadCodeSegment(entrySegID);
    if (!entrySeg) {
        errorMsg = "Application has no valid CODE " + std::to_string(entrySegID) + " segment.";
        return false;
    }

    // Set up CPU registers
    cpu_.a[5] = a5;
    cpu_.a[7] = stackTop;
    mem_.write32(lm::CurrentA5, a5);
    mem_.write32(lm::CurStackBase, curStackBase);

    // Push synthetic ExitToShell trampoline return address so if main does RTS it cleanly exits!
    uint32_t exitTramp = mem_.newPtr(4, true);
    mem_.write16(exitTramp, 0xA9F4); // _ExitToShell
    cpu_.push32(exitTramp);

    // Allocate internal _FinishLoadSeg, _FinishCDEF, _FinishDoubleBack, _FinishUserItem, _FinishMDEF, _FinishMixedMode stubs
    loadSegFinishTramp_ = mem_.newPtr(4, true);
    mem_.write16(loadSegFinishTramp_, 0xAE7F);
    cdefFinishTramp_ = mem_.newPtr(4, true);
    mem_.write16(cdefFinishTramp_, 0xAE7E);
    dbBackFinishTramp_ = mem_.newPtr(4, true);
    mem_.write16(dbBackFinishTramp_, 0xAE7D);
    userItemFinishTramp_ = mem_.newPtr(4, true);
    mem_.write16(userItemFinishTramp_, 0xAE7C);
    mdefFinishTramp_ = mem_.newPtr(4, true);
    mem_.write16(mdefFinishTramp_, 0xAE7A);
    mixedModeFinishTramp_ = mem_.newPtr(4, true);
    mem_.write16(mixedModeFinishTramp_, 0xAE7B);
    actionFinishTramp_ = mem_.newPtr(4, true);
    mem_.write16(actionFinishTramp_, 0xAE79);
    tmFinishTramp_ = mem_.newPtr(4, true);
    mem_.write16(tmFinishTramp_, 0xAE78);
    wdefFinishTramp_ = mem_.newPtr(4, true);
    mem_.write16(wdefFinishTramp_, 0xAE77);
    aeFinishTramp_ = mem_.newPtr(4, true);
    mem_.write16(aeFinishTramp_, 0xAE76);
    nmFinishTramp_ = mem_.newPtr(4, true);
    mem_.write16(nmFinishTramp_, 0xAE75);
    ldefFinishTramp_ = mem_.newPtr(4, true);
    mem_.write16(ldefFinishTramp_, 0xAE74);
    guestProcFinishTramp_ = mem_.newPtr(4, true);
    mem_.write16(guestProcFinishTramp_, 0xAE73);

    // Entry point is jump table entry 0 + 2 (either 0x3F3C ... _LoadSeg or patched 0x4EF9 JMP target)
    cpu_.pc = jtAddr_ + 2;
    cpu_.halted = false;
    appRunning_ = true;

    // Paint clean classic desktop & empty menu bar before app initializes
    qd_.clearTargetSurface();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    if (qd_.colorMode()) {
        qd_.fillPatternColor({0, 0, scrH, scrW}, QuickDraw::PAT_GRAY, {74, 108, 168}, {132, 162, 206});
    } else {
        qd_.fillRect({0, 0, scrH, scrW}, QuickDraw::PAT_GRAY);
    }
    drawAppMenuBar();
    qd_.drawDesktopCorners();
    return true;
}

std::string Toolbox::formatCrashDiagnostics() const {
    std::string out;
    char buf[256];
    if (const ResourceEntry* c0 = findAppResource(fourCC("CODE"), 0); c0 && c0->data.size() >= 16) {
        auto rd32 = [&](size_t o) -> uint32_t {
            return (static_cast<uint32_t>(c0->data[o]) << 24) |
                   (static_cast<uint32_t>(c0->data[o+1]) << 16) |
                   (static_cast<uint32_t>(c0->data[o+2]) << 8) |
                    static_cast<uint32_t>(c0->data[o+3]);
        };
        std::snprintf(buf, sizeof(buf), "CODE 0: aboveA5=$%X belowA5=$%X jtSize=$%X jtOff=$%X\n",
                      rd32(0), rd32(4), rd32(8), rd32(12));
        out += buf;
    }
    uint32_t curPC = cpu_.pc & 0x00FFFFFFu;
    for (const auto& [sid, addr] : loadedSegments_) {
        const ResourceEntry* res = findAppResource(fourCC("CODE"), sid);
        if (!res || res->data.size() < 4) continue;
        size_t hdrLen = (res->data.size() >= 40 && res->data[0] == 0xFF && res->data[1] == 0xFF) ? 40 : 4;
        size_t codeLen = res->data.size() - hdrLen;
        std::snprintf(buf, sizeof(buf), "CODE %d: base=$%06X hdr=%zu len=%zu (hdr0=%02X%02X %02X%02X)\n",
                      sid, addr, hdrLen, codeLen, res->data[0], res->data[1], res->data[2], res->data[3]);
        out += buf;
        if (curPC >= addr && curPC < addr + codeLen + 16) {
            size_t off = static_cast<size_t>(curPC - addr);
            size_t start = (off >= 96) ? ((off - 96) & ~1u) : 0;
            size_t end = std::min(codeLen, off + 32);
            out += "Pristine CODE words around PC:\n";
            for (size_t p = start; p + 2 <= end; p += 16) {
                std::snprintf(buf, sizeof(buf), "  $%06X:", addr + static_cast<uint32_t>(p));
                out += buf;
                for (size_t q = p; q < p + 16 && q + 2 <= end; q += 2) {
                    uint16_t w = static_cast<uint16_t>((static_cast<uint16_t>(res->data[hdrLen + q]) << 8) |
                                                       res->data[hdrLen + q + 1]);
                    std::snprintf(buf, sizeof(buf), " %04X", w);
                    out += buf;
                }
                out += "\n";
            }
        }
    }
    for (const char* tag : {"ZERO", "DATA", "STRS"}) {
        if (const ResourceEntry* r = findAppResource(fourCC(tag), 0)) {
            std::snprintf(buf, sizeof(buf), "'%s' #0 (sz=%zu):", tag, r->data.size());
            out += buf;
            size_t n = std::min<size_t>(24, r->data.size());
            for (size_t i = 0; i < n; ++i) {
                std::snprintf(buf, sizeof(buf), " %02X", r->data[i]);
                out += buf;
            }
            out += "\n";
        }
    }
    return out;
}

void Toolbox::drawAppMenuBar() {
    if (mem_.read16(lm::MBarHeight) == 0) return;
    PortSurface savedSurf = qd_.targetSurface();
    qd_.clearTargetSurface();
    GrafState saved = qd_.state();
    int16_t scrW = static_cast<int16_t>(mem_.screenWidth());
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    qd_.setForeColor({0, 0, 0});
    qd_.setBackColor({255, 255, 255});

    qd_.fillRect({0, 0, 19, scrW}, QuickDraw::PAT_WHITE);
    qd_.moveTo(0, 19);
    qd_.lineTo(static_cast<int16_t>(scrW - 1), 19);

    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;

    int x = 10;
    bool anyBarMenu = false;
    for (const auto& m : menus_) {
        if (m.inMenuBar) { anyBarMenu = true; break; }
    }
    if (!anyBarMenu) {
        if (qd_.colorMode()) qd_.drawRainbowApple(12, 4);
        else qd_.drawStringAt(12, 13, std::string(1, static_cast<char>(CHAR_APPLE_LOGO)));
        qd_.drawStringAt(34, 13, appName_.empty() ? "Application" : appName_);
    } else {
        for (size_t i = 0; i < menus_.size(); ++i) {
            const auto& m = menus_[i];
            if (!m.inMenuBar) continue;
            int w = BitmapFonts::stringWidth(FONT_CHICAGO, m.title);
            MacRect mr = {0, static_cast<int16_t>(x - 6), 19, static_cast<int16_t>(x + w + 6)};
            bool isApple = (m.title.size() == 1 && static_cast<uint8_t>(m.title[0]) == CHAR_APPLE_LOGO);
            if (hilitedMenuID_ != 0 && hilitedMenuID_ == m.menuID) {
                if (qd_.colorMode()) qd_.fillRectRGB(mr, {51, 102, 204});
                else qd_.fillRect(mr, QuickDraw::PAT_BLACK);
                qd_.state().txMode = srcBic;
                qd_.drawStringAt(static_cast<int16_t>(x), 13, m.title);
                qd_.state().txMode = srcOr;
            } else if (isApple && qd_.colorMode()) {
                qd_.drawRainbowApple(x, 4);
            } else {
                qd_.drawStringAt(static_cast<int16_t>(x), 13, m.title);
            }
            x += w + 14;
        }
    }
    qd_.drawDesktopCorners();
    qd_.state() = saved;
    qd_.setTargetSurface(savedSurf);
}

void Toolbox::drawAppChrome() {
    PortSurface savedSurf = qd_.targetSurface();
    qd_.clearTargetSurface();
    GrafState saved = qd_.state();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    if (mem_.read16(lm::MBarHeight) != 0) {
        drawAppMenuBar();
    }
    qd_.drawDesktopCorners();
    qd_.state() = saved;
    qd_.setTargetSurface(savedSurf);
}

void Toolbox::drawWindowChrome(HLEWindow& w, bool active, bool eraseContent) {
    // If window uses a custom 68k WDEF resource, invoke wDraw(0) with automatic safe fallback!
    if (w.wdefHandle && !w.wdefFailed && wdefDepth_ == 0) {
        w.hilited = active;
        if (eraseContent) {
            PortSurface savedSurf = qd_.targetSurface();
            qd_.clearTargetSurface();
            GrafState saved = qd_.state();
            qd_.resetClip();
            qd_.setOrigin(0, 0);
            qd_.penNormal();
            qd_.setForeColor({0, 0, 0});
            qd_.setBackColor({255, 255, 255});
            qd_.fillRect(w.contentRect, QuickDraw::PAT_WHITE);
            qd_.state() = saved;
            qd_.setTargetSurface(savedSurf);
        }
        bool ok = false;
        callWindowDefProc(w, 0 /*wDraw*/, 0, &ok);
        if (ok) return;
    }

    PortSurface savedSurf = qd_.targetSurface();
    qd_.clearTargetSurface();
    GrafState saved = qd_.state();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    qd_.setForeColor({0, 0, 0});
    qd_.setBackColor({255, 255, 255});

    const MacRect& r = w.contentRect;
    int16_t baseProc = static_cast<int16_t>(w.procID & 0x000Fu);
    bool isFloatingWDEF = (w.procID >= 2048 || w.procID == 544);

    if (!isFloatingWDEF && (baseProc == 1 || baseProc == 2 || baseProc == 3)) {
        // dBoxProc (1), plainDBox (2), altDBoxProc (3): NO title bar!
        if (eraseContent) {
            qd_.fillRect(r, QuickDraw::PAT_WHITE);
        }
        if (baseProc == 1) {
            // Double-bordered modal dialog box
            MacRect outer = {static_cast<int16_t>(r.top - 4), static_cast<int16_t>(r.left - 4),
                             static_cast<int16_t>(r.bottom + 4), static_cast<int16_t>(r.right + 4)};
            qd_.frameRect(outer);
            qd_.frameRect({static_cast<int16_t>(r.top - 1), static_cast<int16_t>(r.left - 1),
                           static_cast<int16_t>(r.bottom + 1), static_cast<int16_t>(r.right + 1)});
        } else if (baseProc == 3) {
            // altDBoxProc: 1px border + 2px drop shadow
            qd_.fillRect({static_cast<int16_t>(r.top + 2), r.right,
                          static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)}, QuickDraw::PAT_BLACK);
            qd_.fillRect({r.bottom, static_cast<int16_t>(r.left + 2),
                          static_cast<int16_t>(r.bottom + 2), static_cast<int16_t>(r.right + 2)}, QuickDraw::PAT_BLACK);
            qd_.frameRect(r);
        } else {
            // plainDBox (2): simple 1px border (skipped if covering entire screen)
            if (r.left > 0 || r.top > 0 || r.right < static_cast<int16_t>(mem_.screenWidth()) ||
                r.bottom < static_cast<int16_t>(mem_.screenHeight())) {
                qd_.frameRect(r);
            }
        }
    } else if (isFloatingWDEF) {
        // Compact floating utility / tear-off palette window (WDEF 128 or MacPaint 2.0 WDEF 34)
        int16_t titleH = 11;
        MacRect tb = {static_cast<int16_t>(r.top - titleH), r.left, r.top, r.right};
        if (eraseContent) qd_.fillRect(r, QuickDraw::PAT_WHITE);
        qd_.fillRect(tb, QuickDraw::PAT_WHITE);
        if (active || w.procID == 544) {
            qd_.fillRect({static_cast<int16_t>(tb.top + 1), static_cast<int16_t>(tb.left + 1),
                          static_cast<int16_t>(tb.bottom - 1), static_cast<int16_t>(tb.right - 1)},
                         QuickDraw::PAT_GRAY);
            if (w.hasGoAway || w.procID == 544) {
                MacRect cb = {static_cast<int16_t>(tb.top + 2), static_cast<int16_t>(tb.left + 6),
                              static_cast<int16_t>(tb.top + 9), static_cast<int16_t>(tb.left + 13)};
                qd_.fillRect(cb, QuickDraw::PAT_WHITE);
                qd_.frameRect(cb);
            }
        }
        // Subtle 1px drop shadow + outer frame
        qd_.fillRect({static_cast<int16_t>(tb.top + 1), r.right,
                      static_cast<int16_t>(r.bottom + 1), static_cast<int16_t>(r.right + 1)}, QuickDraw::PAT_BLACK);
        qd_.fillRect({r.bottom, static_cast<int16_t>(r.left + 1),
                      static_cast<int16_t>(r.bottom + 1), static_cast<int16_t>(r.right + 1)}, QuickDraw::PAT_BLACK);
        qd_.frameRect({tb.top, r.left, r.bottom, r.right});
        qd_.moveTo(r.left, static_cast<int16_t>(r.top - 1));
        qd_.lineTo(static_cast<int16_t>(r.right - 1), static_cast<int16_t>(r.top - 1));
    } else {
        // Standard document window (0=documentProc, 4=noGrowDocProc, 8=zoomDocProc, 12=zoomNoGrow).
        // Always delegate to QuickDraw::drawWindowFrame so custom-CLUT games get crisp B&W chrome!
        bool hasGrow = (w.procID == 0 || w.procID == 8);
        bool hasZoom = (w.procID == 8 || w.procID == 12);
        qd_.drawWindowFrame(r, w.title, active, w.hasGoAway, hasGrow, hasZoom, false, w.procID, eraseContent);
    }
    qd_.state() = saved;
    qd_.setTargetSurface(savedSurf);
}

void Toolbox::drawGrowIcon(HLEWindow& w, bool active) {
    if (!w.visible) return;
    if (w.wdefHandle && !w.wdefFailed && wdefDepth_ == 0) {
        w.hilited = active;
        bool ok = false;
        callWindowDefProc(w, 6 /*wDrawGIcon*/, 0, &ok);
        if (ok) return;
    }
    if (w.procID != 0 && w.procID != 8) return;
    const MacRect& r = w.contentRect;
    if (r.width() < 16 || r.height() < 16) return;

    PortSurface savedSurf = qd_.targetSurface();
    qd_.clearTargetSurface();
    GrafState saved = qd_.state();
    qd_.setClipRect(r);
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    qd_.setForeColor({0, 0, 0});
    qd_.setBackColor({255, 255, 255});

    bool usePlatinum = qd_.colorMode() && !mem_.indexedColorMode();
    int gx = r.right - 16;
    int gy = r.bottom - 16;
    MacRect gbox = {static_cast<int16_t>(gy), static_cast<int16_t>(gx), r.bottom, r.right};
    if (usePlatinum) qd_.fillRectRGB(gbox, {228, 228, 238});
    else qd_.fillRect(gbox, QuickDraw::PAT_WHITE);
    qd_.frameRect(gbox);

    if (active) {
        if (usePlatinum) qd_.setForeColor({60, 64, 104});
        qd_.frameRect({static_cast<int16_t>(gy + 3), static_cast<int16_t>(gx + 3),
                       static_cast<int16_t>(gy + 10), static_cast<int16_t>(gx + 10)});
        MacRect inner = {static_cast<int16_t>(gy + 5), static_cast<int16_t>(gx + 5),
                         static_cast<int16_t>(gy + 13), static_cast<int16_t>(gx + 13)};
        if (usePlatinum) qd_.fillRectRGB(inner, {204, 206, 226});
        else qd_.fillRect(inner, QuickDraw::PAT_WHITE);
        qd_.frameRect(inner);
        qd_.setForeColor({0, 0, 0});
    }

    qd_.state() = saved;
    qd_.setTargetSurface(savedSurf);
    mem_.markDisplayDirty();
}

void Toolbox::redrawDesktopAndWindows() {
    PortSurface savedSurf = qd_.targetSurface();
    qd_.clearTargetSurface();
    GrafState saved = qd_.state();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    int16_t scrW = static_cast<int16_t>(mem_.screenWidth());
    int16_t scrH = static_cast<int16_t>(mem_.screenHeight());
    int16_t mbarH = static_cast<int16_t>(mem_.read16(lm::MBarHeight));
    if (qd_.colorMode()) {
        qd_.fillPatternColor({mbarH, 0, scrH, scrW}, QuickDraw::PAT_GRAY, {74, 108, 168}, {132, 162, 206});
    } else {
        qd_.fillRect({mbarH, 0, scrH, scrW}, QuickDraw::PAT_GRAY);
    }
    HLEWindow* fw = frontWindow();
    for (auto& w : windows_) {
        if (!w.visible) continue;
        if (findDialogByPtr(w.ptr)) {
            drawDialog(w.ptr);
        } else {
            drawWindowChrome(w, (&w == fw), true);
            w.frameDrawn = true;
        }
        w.needsUpdate = true;
    }
    if (mbarH != 0) drawAppMenuBar();
    qd_.state() = saved;
    qd_.setTargetSurface(savedSurf);
}

bool Toolbox::pollWebEngineChanges() {
    bool changed = web_.poll();
    if (!changed && (web_.currentUrl() != lastWebUrl_ ||
                     web_.pageTitle() != lastWebTitle_ ||
                     web_.statusText() != lastWebStatus_ ||
                     web_.pageHtml().size() != lastWebHtmlSize_ ||
                     web_.contentHeight() != lastWebContentH_ ||
                     web_.scrollY() != lastWebScrollY_)) {
        changed = true;
    }
    return changed;
}

void Toolbox::snapshotWebEngineState() {
    lastWebUrl_ = web_.currentUrl();
    lastWebTitle_ = web_.pageTitle();
    lastWebStatus_ = web_.statusText();
    lastWebHtmlSize_ = web_.pageHtml().size();
    lastWebContentH_ = web_.contentHeight();
    lastWebScrollY_ = web_.scrollY();
}

size_t Toolbox::hitTestWebUrlCharIndex(int globalX) const {
    if (webUrlEditText_.empty()) return 0;
    int relX = globalX - (webUrlRectGlobal_.left + 4) + webUrlScrollX_;
    if (relX <= 0) return 0;
    int accum = 0;
    for (size_t i = 0; i < webUrlEditText_.size(); ++i) {
        int cw = BitmapFonts::charWidth(FONT_GENEVA, static_cast<uint8_t>(webUrlEditText_[i]), 0);
        if (relX < accum + (cw / 2)) return i;
        accum += cw;
    }
    return webUrlEditText_.size();
}

void Toolbox::focusWebUrlBar(int mode, int clickGlobalX) {
    if (mode == 0) {
        if (webUrlFocused_ || webUrlDragging_) {
            webUrlFocused_ = false;
            webUrlDragging_ = false;
            webUrlDragMoved_ = false;
            webUrlSelAnchor_ = 0;
            webUrlCursorPos_ = 0;
            webNeedsRepaint_ = true;
            if (auto* fw = frontWindow()) fw->needsUpdate = true;
            mem_.markDisplayDirty();
        }
        return;
    }

    web_.blurFocusedInput();
    web_.clearTextSelection();

    if (mode == 2) {
        // Cmd+L / Go -> Open Location...: focus & select entire URL cleanly
        if (!webUrlFocused_) {
            webUrlEditText_ = web_.currentUrl();
            webUrlScrollX_ = 0;
        }
        webUrlFocused_ = true;
        webUrlDragging_ = false;
        webUrlDragMoved_ = false;
        webUrlSelAnchor_ = 0;
        webUrlCursorPos_ = webUrlEditText_.size();
        webUrlBlinkStartTick_ = ticks_;
        webUrlLastBlinkPhase_ = 0;
        webNeedsRepaint_ = true;
        if (auto* fw = frontWindow()) fw->needsUpdate = true;
        mem_.markDisplayDirty();
        return;
    }

    // mode == 1: mouse click inside URL bar
    int gx = (clickGlobalX >= 0) ? clickGlobalX : static_cast<int>(mousePos_.h);
    bool multiClick = (ticks_ - lastWebUrlClickTick_ <= 30u) && (std::abs(gx - lastWebUrlClickX_) <= 6);
    webUrlClickCount_ = multiClick ? ((webUrlClickCount_ % 3) + 1) : 1;
    lastWebUrlClickTick_ = ticks_;
    lastWebUrlClickX_ = gx;

    if (!webUrlFocused_) {
        webUrlEditText_ = web_.currentUrl();
        webUrlScrollX_ = 0;
        webUrlFocused_ = true;
        webUrlSelAnchor_ = 0;
        webUrlCursorPos_ = webUrlEditText_.size();
        webUrlDragging_ = mouseBtnDown_;
        webUrlDragMoved_ = false;
        webUrlDragStartX_ = gx;
    } else if (webUrlClickCount_ >= 3) {
        webUrlSelAnchor_ = 0;
        webUrlCursorPos_ = webUrlEditText_.size();
        webUrlDragging_ = false;
        webUrlDragMoved_ = false;
    } else if (webUrlClickCount_ == 2) {
        size_t pos = hitTestWebUrlCharIndex(gx);
        auto isWordChar = [](unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                   (c >= '0' && c <= '9') || c == '_';
        };
        if (pos >= webUrlEditText_.size() && !webUrlEditText_.empty()) pos = webUrlEditText_.size() - 1;
        if (!webUrlEditText_.empty()) {
            bool wantWord = isWordChar(static_cast<unsigned char>(webUrlEditText_[pos]));
            size_t s = pos;
            while (s > 0 && isWordChar(static_cast<unsigned char>(webUrlEditText_[s - 1])) == wantWord) --s;
            size_t e = pos + 1;
            while (e < webUrlEditText_.size() && isWordChar(static_cast<unsigned char>(webUrlEditText_[e])) == wantWord) ++e;
            webUrlSelAnchor_ = s;
            webUrlCursorPos_ = e;
        }
        webUrlDragging_ = false;
        webUrlDragMoved_ = false;
    } else {
        size_t pos = hitTestWebUrlCharIndex(gx);
        if ((curModifiers_ & 0x0200u) != 0) {
            webUrlCursorPos_ = pos;
        } else {
            webUrlSelAnchor_ = pos;
            webUrlCursorPos_ = pos;
        }
        webUrlDragging_ = mouseBtnDown_;
        webUrlDragMoved_ = true;
        webUrlDragStartX_ = gx;
    }

    webUrlBlinkStartTick_ = ticks_;
    webUrlLastBlinkPhase_ = 0;
    webNeedsRepaint_ = true;
    if (auto* fw = frontWindow()) fw->needsUpdate = true;
    mem_.markDisplayDirty();
}

int Toolbox::handleWebUrlKey(uint8_t ascii, uint16_t modifiers) {
    if (!webUrlFocused_) return 0;

    bool cmd = (modifiers & 0x0100u) != 0;
    bool shift = (modifiers & 0x0200u) != 0;
    size_t selLo = std::min(webUrlSelAnchor_, webUrlCursorPos_);
    size_t selHi = std::max(webUrlSelAnchor_, webUrlCursorPos_);
    auto eraseSelection = [&]() -> bool {
        if (selLo < selHi) {
            webUrlEditText_.erase(selLo, selHi - selLo);
            webUrlSelAnchor_ = selLo;
            webUrlCursorPos_ = selLo;
            return true;
        }
        return false;
    };

    webUrlBlinkStartTick_ = ticks_;
    webUrlLastBlinkPhase_ = 0;

    if (cmd) {
        uint8_t lo = (ascii >= 'A' && ascii <= 'Z') ? static_cast<uint8_t>(ascii + 32) : ascii;
        if (lo == 'a' || lo == 'l') {
            webUrlSelAnchor_ = 0;
            webUrlCursorPos_ = webUrlEditText_.size();
            webNeedsRepaint_ = true;
            return 1;
        }
        if (lo == 'c') {
            std::string clip = (selLo < selHi) ? webUrlEditText_.substr(selLo, selHi - selLo) : webUrlEditText_;
            if (!clip.empty()) setHostClipboardText(clip);
            return 1;
        }
        if (lo == 'x') {
            std::string clip = (selLo < selHi) ? webUrlEditText_.substr(selLo, selHi - selLo) : webUrlEditText_;
            if (!clip.empty()) setHostClipboardText(clip);
            if (selLo < selHi) {
                eraseSelection();
            } else {
                webUrlEditText_.clear();
                webUrlSelAnchor_ = 0;
                webUrlCursorPos_ = 0;
            }
            webNeedsRepaint_ = true;
            return 1;
        }
        if (lo == 'v') {
            std::string raw = getHostClipboardText();
            std::string clean;
            clean.reserve(raw.size());
            for (unsigned char c : raw) {
                if (c >= 32 && c < 127) clean.push_back(static_cast<char>(c));
            }
            eraseSelection();
            if (!clean.empty()) {
                size_t avail = (webUrlEditText_.size() < 512) ? (512 - webUrlEditText_.size()) : 0;
                if (clean.size() > avail) clean.resize(avail);
                webUrlEditText_.insert(webUrlCursorPos_, clean);
                webUrlCursorPos_ += clean.size();
                webUrlSelAnchor_ = webUrlCursorPos_;
            }
            webNeedsRepaint_ = true;
            return 1;
        }
        return 0; // Let Cmd+Q, Cmd+R, etc. fall through
    }

    if (ascii == '\r' || ascii == '\n' || ascii == 3) {
        std::string target = webUrlEditText_;
        size_t s = 0;
        while (s < target.size() && (target[s] == ' ' || target[s] == '\t')) ++s;
        size_t e = target.size();
        while (e > s && (target[e - 1] == ' ' || target[e - 1] == '\t')) --e;
        target = target.substr(s, e - s);
        webUrlFocused_ = false;
        webUrlDragging_ = false;
        webUrlDragMoved_ = false;
        webUrlSelAnchor_ = 0;
        webUrlCursorPos_ = 0;
        if (!target.empty()) {
            web_.navigate(target);
        }
        webNeedsRepaint_ = true;
        return 2;
    }
    if (ascii == 27) { // Escape: cancel & restore current URL
        webUrlFocused_ = false;
        webUrlDragging_ = false;
        webUrlDragMoved_ = false;
        webUrlEditText_ = web_.currentUrl();
        webUrlSelAnchor_ = 0;
        webUrlCursorPos_ = webUrlEditText_.size();
        webNeedsRepaint_ = true;
        return 3;
    }
    if (ascii == 8) { // Backspace
        if (!eraseSelection() && webUrlCursorPos_ > 0) {
            webUrlEditText_.erase(webUrlCursorPos_ - 1, 1);
            webUrlCursorPos_--;
            webUrlSelAnchor_ = webUrlCursorPos_;
        }
        webNeedsRepaint_ = true;
        return 1;
    }
    if (ascii == 127) { // Forward delete
        if (!eraseSelection() && webUrlCursorPos_ < webUrlEditText_.size()) {
            webUrlEditText_.erase(webUrlCursorPos_, 1);
            webUrlSelAnchor_ = webUrlCursorPos_;
        }
        webNeedsRepaint_ = true;
        return 1;
    }
    if (ascii == 28) { // Left arrow
        if (!shift && selLo < selHi) {
            webUrlCursorPos_ = selLo;
            webUrlSelAnchor_ = selLo;
        } else {
            if (webUrlCursorPos_ > 0) webUrlCursorPos_--;
            if (!shift) webUrlSelAnchor_ = webUrlCursorPos_;
        }
        webNeedsRepaint_ = true;
        return 1;
    }
    if (ascii == 29) { // Right arrow
        if (!shift && selLo < selHi) {
            webUrlCursorPos_ = selHi;
            webUrlSelAnchor_ = selHi;
        } else {
            if (webUrlCursorPos_ < webUrlEditText_.size()) webUrlCursorPos_++;
            if (!shift) webUrlSelAnchor_ = webUrlCursorPos_;
        }
        webNeedsRepaint_ = true;
        return 1;
    }
    if (ascii == 1) { // Home
        webUrlCursorPos_ = 0;
        if (!shift) webUrlSelAnchor_ = 0;
        webNeedsRepaint_ = true;
        return 1;
    }
    if (ascii == 4) { // End
        webUrlCursorPos_ = webUrlEditText_.size();
        if (!shift) webUrlSelAnchor_ = webUrlCursorPos_;
        webNeedsRepaint_ = true;
        return 1;
    }
    if (ascii >= 32 && ascii < 127) {
        eraseSelection();
        if (webUrlEditText_.size() < 512) {
            webUrlEditText_.insert(webUrlCursorPos_, 1, static_cast<char>(ascii));
            webUrlCursorPos_++;
            webUrlSelAnchor_ = webUrlCursorPos_;
        }
        webNeedsRepaint_ = true;
        return 1;
    }
    return 1; // Consume stray control keys while URL bar is focused
}

void Toolbox::drawWebUrlBar(const MacRect& r) {
    webUrlRectLocal_ = r;
    const MacPoint& orig = qd_.state().origin;
    webUrlRectGlobal_ = {
        static_cast<int16_t>(r.top + orig.v),
        static_cast<int16_t>(r.left + orig.h),
        static_cast<int16_t>(r.bottom + orig.v),
        static_cast<int16_t>(r.right + orig.h)
    };

    GrafState saved = qd_.state();
    qd_.penNormal();
    qd_.fillRect(r, QuickDraw::PAT_WHITE);

    if (webUrlFocused_) {
        if (qd_.colorMode()) qd_.setForeColor({38, 102, 204});
        else                 qd_.setForeColor({0, 0, 0});
        qd_.frameRect(r);
        qd_.frameRect({static_cast<int16_t>(r.top + 1), static_cast<int16_t>(r.left + 1),
                       static_cast<int16_t>(r.bottom - 1), static_cast<int16_t>(r.right - 1)});
    } else {
        qd_.setForeColor({0, 0, 0});
        qd_.frameRect(r);
    }

    const std::string& text = webUrlFocused_ ? webUrlEditText_ : web_.currentUrl();
    qd_.state().txFont = FONT_GENEVA;
    qd_.state().txSize = 9;
    qd_.state().txFace = 0;
    qd_.state().txMode = srcOr;

    MacRect inner = {
        static_cast<int16_t>(r.top + 2),
        static_cast<int16_t>(r.left + 4),
        static_cast<int16_t>(r.bottom - 2),
        static_cast<int16_t>(r.right - 4)
    };
    if (inner.empty()) {
        qd_.state() = saved;
        return;
    }

    auto measurePrefix = [&](size_t n) -> int {
        int w = 0;
        size_t lim = std::min(n, text.size());
        for (size_t i = 0; i < lim; ++i) {
            w += BitmapFonts::charWidth(FONT_GENEVA, static_cast<uint8_t>(text[i]), 0);
        }
        return w;
    };

    size_t caretPos = webUrlFocused_ ? std::min(webUrlCursorPos_, text.size()) : 0;
    int caretX = measurePrefix(caretPos);
    int innerW = std::max(8, inner.width() - 4);
    if (!webUrlFocused_) {
        webUrlScrollX_ = 0;
    } else {
        if (caretX < webUrlScrollX_) webUrlScrollX_ = caretX;
        else if (caretX - webUrlScrollX_ > innerW) webUrlScrollX_ = caretX - innerW;
        if (webUrlScrollX_ < 0) webUrlScrollX_ = 0;
    }

    MacRect innerGlobal = {
        static_cast<int16_t>(inner.top + orig.v),
        static_cast<int16_t>(inner.left + orig.h),
        static_cast<int16_t>(inner.bottom + orig.v),
        static_cast<int16_t>(inner.right + orig.h)
    };
    qd_.setClipRect(innerGlobal);

    size_t selLo = webUrlFocused_ ? std::min(std::min(webUrlSelAnchor_, webUrlCursorPos_), text.size()) : 0;
    size_t selHi = webUrlFocused_ ? std::min(std::max(webUrlSelAnchor_, webUrlCursorPos_), text.size()) : 0;
    MacRect selRect{};
    bool hasSel = webUrlFocused_ && (selLo < selHi);
    if (hasSel) {
        int sx0 = inner.left + measurePrefix(selLo) - webUrlScrollX_;
        int sx1 = inner.left + measurePrefix(selHi) - webUrlScrollX_;
        int c0 = std::clamp(sx0, static_cast<int>(inner.left), static_cast<int>(inner.right));
        int c1 = std::clamp(sx1, static_cast<int>(inner.left), static_cast<int>(inner.right));
        if (c1 > c0) {
            selRect = {inner.top, static_cast<int16_t>(c0), inner.bottom, static_cast<int16_t>(c1)};
            if (qd_.colorMode()) {
                qd_.setForeColor({176, 210, 255});
                qd_.fillRect(selRect, QuickDraw::PAT_BLACK);
            }
        }
    }

    qd_.setForeColor({0, 0, 0});
    int textX = inner.left - webUrlScrollX_;
    int textY = r.bottom - 5;
    qd_.drawStringAt(static_cast<int16_t>(textX), static_cast<int16_t>(textY), text);

    if (hasSel && !qd_.colorMode() && !selRect.empty()) {
        qd_.invertRect(selRect);
    }

    if (webUrlFocused_ && !hasSel) {
        bool showCaret = (((ticks_ - webUrlBlinkStartTick_) / 24u) & 1u) == 0u;
        if (showCaret) {
            int cx = std::clamp(inner.left + caretX - webUrlScrollX_,
                                static_cast<int>(inner.left), static_cast<int>(inner.right - 1));
            qd_.setForeColor({0, 0, 0});
            qd_.fillRect({static_cast<int16_t>(r.top + 3), static_cast<int16_t>(cx),
                          static_cast<int16_t>(r.bottom - 3), static_cast<int16_t>(cx + 1)},
                         QuickDraw::PAT_BLACK);
        }
    }

    qd_.state() = saved;
}

void Toolbox::tickFrame(int maxInstructions) {
    ticks_++;
    mem_.write32(lm::Ticks, ticks_);
    uint32_t macTime = static_cast<uint32_t>(std::time(nullptr)) + 2082844800u;
    mem_.write32(lm::Time, macTime);
    if (audio_) audio_->advancePlayback(1.0f / 60.0f);

    if (!appRunning_) return;
    if (cpu_.halted) {
        if (!cpu_.lastError.empty() && !crashDialogDrawn_) {
            appCrashed_ = true;
            drawCrashDialog();
        }
        return;
    }

    consecutiveNullEvents_ = 0;
    consecutiveTickPolls_ = 0;
    idleYieldFrame_ = false;
    cpu_.yieldRequested = false;

    // Pump async WebEngine HTTP/CSS/image/video/GIF/rAF updates & URL caret blink BEFORE CPU slice
    // so MacWeb (68k) immediately receives updateEvt & repaints on the same frame without requiring a click!
    if (appRunning_ && !cpu_.halted && webUsedInApp_) {
        bool webChanged = pollWebEngineChanges();
        if (webUrlFocused_ && webUrlSelAnchor_ == webUrlCursorPos_) {
            uint32_t blinkPhase = (ticks_ - webUrlBlinkStartTick_) / 24u;
            if (blinkPhase != webUrlLastBlinkPhase_) {
                webUrlLastBlinkPhase_ = blinkPhase;
                webChanged = true;
            }
        }
        if (webChanged || webNeedsRepaint_) {
            webNeedsRepaint_ = true;
            if (auto* fw = frontWindow()) fw->needsUpdate = true;
            mem_.markDisplayDirty();
        }
    }

    if (isSpeedUnlocked() || turboSpeed_) {
        // Unlocked / Turbo Mode: Run at full host speed up to a 10ms 60Hz frame budget
        // (and up to 1M insns/frame when headless), yielding cleanly when app goes idle.
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(10);
        int ranTotal = 0;
        while (appRunning_ && !cpu_.halted && !idleYieldFrame_) {
            int ran = cpu_.run(16384);
            ranTotal += ran;
            if (ran == 0 || ranTotal >= 1000000) break;
            if (std::chrono::steady_clock::now() >= deadline) break;
        }
    } else {
        // Classic Mode / legacy fallback: authentic 16 MHz-class 68000 per-frame instruction budget
        int remaining = maxInstructions;
        while (remaining > 0 && appRunning_ && !cpu_.halted && !idleYieldFrame_) {
            int chunk = std::min(remaining, 4096);
            int ran = cpu_.run(chunk);
            remaining -= ran;
            if (ran == 0) break;
        }
    }

    // Eliminate mid-blit cursor flicker (e.g. DinoPark Tycoon's _HideCursor -> software blit -> _ShowCursor):
    // 1. If the app just entered _HideCursor during this frame (cursorHiddenConsecutiveFrames_ == 0), grant
    //    a bounded 24,000-insn completion grace slice so split blits finish & reach _ShowCursor on the same frame.
    // 2. Require kCursorHideDebounceFrames (3) consecutive frames ending with cursorHideLevel_ < 0 before hiding
    //    the non-destructive overlay cursor; _ShowCursor/_InitCursor restores visibility immediately (0 latency).
    if (appRunning_ && !cpu_.halted && cursorHideLevel_ < 0) {
        if (cursorHiddenConsecutiveFrames_ == 0 && !idleYieldFrame_) {
            int grace = 24000;
            while (grace > 0 && appRunning_ && !cpu_.halted && !idleYieldFrame_ && cursorHideLevel_ < 0) {
                int ran = cpu_.run(std::min(grace, 2048));
                grace -= ran;
                if (ran == 0) break;
            }
        }
        if (cursorHideLevel_ < 0) {
            cursorHiddenConsecutiveFrames_++;
            if (cursorHiddenConsecutiveFrames_ >= kCursorHideDebounceFrames) {
                cursorHidden_ = true;
            }
        } else {
            cursorHiddenConsecutiveFrames_ = 0;
            cursorHidden_ = false;
        }
    } else {
        cursorHiddenConsecutiveFrames_ = 0;
        cursorHidden_ = false;
    }

    if (appRunning_ && !cpu_.halted && !tmTasks_.empty()) {
        pumpTimeManagerTasks();
    }
    if (appRunning_ && !cpu_.halted && !vblTasks_.empty()) {
        pumpVBLTasks();
    }
    if (appRunning_ && !cpu_.halted && !nmQueue_.empty()) {
        pumpNotifications();
    }
    if (appRunning_ && !cpu_.halted && dbStream_.active) {
        pumpDoubleBufferAudio();
    }
    if (soundDriverAsyncPB_ != 0 && (!audio_ || !audio_->isChannelBusy(MacAudio::SOUND_DRIVER_CHANNEL))) {
        mem_.write16(soundDriverAsyncPB_ + 16, 0); // ioResult = noErr (async .Sound Write completed!)
        soundDriverAsyncPB_ = 0;
    }
    if (appRunning_ && web_.isHoldingScrollbar() && web_.tickScrollbarHold(16)) {
        webNeedsRepaint_ = true;
        if (auto* fw = frontWindow()) fw->needsUpdate = true;
        mem_.markDisplayDirty();
    }

    if (appRunning_ && cpu_.halted && !cpu_.lastError.empty() && !crashDialogDrawn_) {
        appCrashed_ = true;
        drawCrashDialog();
    }
    PortSurface savedSurf = qd_.targetSurface();
    qd_.clearTargetSurface();
    qd_.drawDesktopCorners();
    qd_.setTargetSurface(savedSurf);
}

void Toolbox::drawCrashDialog() {
    crashDialogDrawn_ = true;
    PortSurface savedSurf = qd_.targetSurface();
    qd_.clearTargetSurface();
    GrafState saved = qd_.state();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();

    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    int bw = std::min(430, sw - 24);
    int bh = 132;
    int bx = (sw - bw) / 2;
    int by = (sh - bh) / 2;
    MacRect box = {static_cast<int16_t>(by), static_cast<int16_t>(bx),
                   static_cast<int16_t>(by + bh), static_cast<int16_t>(bx + bw)};

    // Classic Mac System Error (Bomb) Dialog
    qd_.fillRect({static_cast<int16_t>(box.top + 3), box.right,
                  static_cast<int16_t>(box.bottom + 3), static_cast<int16_t>(box.right + 3)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({box.bottom, static_cast<int16_t>(box.left + 3),
                  static_cast<int16_t>(box.bottom + 3), static_cast<int16_t>(box.right + 3)}, QuickDraw::PAT_BLACK);
    qd_.fillRect(box, QuickDraw::PAT_WHITE);
    qd_.frameRect(box);
    qd_.frameRect({static_cast<int16_t>(box.top + 3), static_cast<int16_t>(box.left + 3),
                   static_cast<int16_t>(box.bottom - 3), static_cast<int16_t>(box.right - 3)});

    // Little retro bomb badge on left
    MacRect bombBox = {static_cast<int16_t>(by + 16), static_cast<int16_t>(bx + 16),
                       static_cast<int16_t>(by + 48), static_cast<int16_t>(bx + 48)};
    qd_.fillOval(bombBox, QuickDraw::PAT_BLACK);
    qd_.moveTo(static_cast<int16_t>(bx + 32), static_cast<int16_t>(by + 16));
    qd_.lineTo(static_cast<int16_t>(bx + 42), static_cast<int16_t>(by + 10));

    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    qd_.setForeColor({0, 0, 0});
    qd_.drawStringAt(static_cast<int16_t>(bx + 60), static_cast<int16_t>(by + 28),
                     "Sorry, a system error occurred.");
    qd_.state().txFont = FONT_GENEVA;
    std::string appLine = "Application: \"" + (appName_.empty() ? std::string("68k App") : appName_) + "\"";
    qd_.drawStringAt(static_cast<int16_t>(bx + 60), static_cast<int16_t>(by + 48), appLine);

    std::string errLine = cpu_.lastError;
    if (errLine.size() > 54) errLine = errLine.substr(0, 51) + "...";
    qd_.drawStringAt(static_cast<int16_t>(bx + 60), static_cast<int16_t>(by + 66), errLine);
    std::string hintLine = "Press Ctrl+D for Debugger, or click Return to Finder.";
    const auto& tlog = trapLog();
    if (!tlog.empty()) {
        const auto& lt = tlog.back();
        char tbuf[80];
        std::snprintf(tbuf, sizeof(tbuf), "Last trap: $%04X (%s) | Ctrl+D Debugger", lt.trap, lt.name.c_str());
        hintLine = tbuf;
    }
    qd_.drawStringAt(static_cast<int16_t>(bx + 60), static_cast<int16_t>(by + 84), hintLine);

    MacRect btn = {static_cast<int16_t>(by + bh - 34), static_cast<int16_t>(bx + bw - 142),
                   static_cast<int16_t>(by + bh - 14), static_cast<int16_t>(bx + bw - 16)};
    qd_.drawButton(btn, "Return to Finder", true);
    qd_.drawDesktopCorners();
    qd_.state() = saved;
    qd_.setTargetSurface(savedSurf);
}

void Toolbox::postMouseDown(int x, int y, uint16_t modifiers) {
    mousePos_ = {static_cast<int16_t>(y), static_cast<int16_t>(x)};
    mouseBtnDown_ = true;
    curModifiers_ = modifiers & ~0x0080u;
    mem_.writePoint(lm::Mouse, mousePos_);
    mem_.write8(lm::MBState, 0x00);

    MacEvent ev;
    ev.what = MacEventWhat::mouseDown;
    ev.when = ticks_;
    ev.where = mousePos_;
    ev.modifiers = curModifiers_;
    events_.push_back(ev);
}

void Toolbox::postMouseUp(int x, int y, uint16_t modifiers) {
    mousePos_ = {static_cast<int16_t>(y), static_cast<int16_t>(x)};
    mouseBtnDown_ = false;
    webUrlDragging_ = false;
    webUrlDragMoved_ = false;
    web_.endScrollbarDrag();
    if (webUsedInApp_ && web_.isSelectingText()) {
        web_.endTextSelection();
        webNeedsRepaint_ = true;
        if (auto* fw = frontWindow()) fw->needsUpdate = true;
        mem_.markDisplayDirty();
    }
    curModifiers_ = modifiers | 0x0080u;
    mem_.writePoint(lm::Mouse, mousePos_);
    mem_.write8(lm::MBState, 0x80);

    MacEvent ev;
    ev.what = mouseUp;
    ev.when = ticks_;
    ev.where = mousePos_;
    ev.modifiers = curModifiers_;
    events_.push_back(ev);
}

void Toolbox::postMouseMove(int x, int y, bool buttonDown) {
    mousePos_ = {static_cast<int16_t>(y), static_cast<int16_t>(x)};
    mouseBtnDown_ = buttonDown;
    mem_.writePoint(lm::Mouse, mousePos_);
    mem_.write8(lm::MBState, buttonDown ? 0x00 : 0x80);
    if (webUsedInApp_ && !webUrlRectGlobal_.empty()) {
        if (webUrlRectGlobal_.contains(x, y)) {
            customCursor_ = QuickDraw::standardCursor(CURSOR_IBEAM);
            hasCustomCursor_ = true;
            webUrlHoverCursor_ = true;
        } else if (webUrlHoverCursor_) {
            webUrlHoverCursor_ = false;
            hasCustomCursor_ = false;
        }
    }
    if (buttonDown && webUsedInApp_ && webUrlDragging_ && webUrlFocused_) {
        if (!webUrlDragMoved_ && std::abs(x - webUrlDragStartX_) >= 3) {
            webUrlDragMoved_ = true;
            webUrlSelAnchor_ = hitTestWebUrlCharIndex(webUrlDragStartX_);
        }
        if (webUrlDragMoved_) {
            webUrlCursorPos_ = hitTestWebUrlCharIndex(x);
            webNeedsRepaint_ = true;
            if (auto* fw = frontWindow()) fw->needsUpdate = true;
            mem_.markDisplayDirty();
        }
    } else if (buttonDown && web_.isDraggingScrollbar()) {
        web_.handleScrollbarDrag(y);
        webNeedsRepaint_ = true;
        if (auto* fw = frontWindow()) fw->needsUpdate = true;
        mem_.markDisplayDirty();
    } else if (buttonDown && webUsedInApp_ && web_.isSelectingText() && !webViewportGlobal_.empty()) {
        int vx = x - webViewportGlobal_.left;
        int vy = y - webViewportGlobal_.top;
        if (web_.updateTextSelection(vx, vy)) {
            webNeedsRepaint_ = true;
            if (auto* fw = frontWindow()) fw->needsUpdate = true;
            mem_.markDisplayDirty();
        }
    } else if (!buttonDown && webUsedInApp_ && !webViewportGlobal_.empty() &&
               webViewportGlobal_.contains(x, y)) {
        int vx = x - webViewportGlobal_.left;
        int vy = y - webViewportGlobal_.top;
        web_.handleMouseMove(vx, vy, webViewportLocal_, true);
    }
}

std::string Toolbox::getHostClipboardText() const {
    if (onGetClipboard) {
        return onGetClipboard();
    }
    return scrapText_;
}

void Toolbox::setHostClipboardText(const std::string& text) {
    scrapText_ = text;
    scrapCount_++;
    if (onSetClipboard) {
        onSetClipboard(text);
    }
}

void Toolbox::setKeyMapBit(uint8_t macVk, bool down) {
    if (macVk >= 128) return;
    if (down) keyMap_[macVk >> 3] |= static_cast<uint8_t>(1u << (macVk & 7));
    else      keyMap_[macVk >> 3] &= static_cast<uint8_t>(~(1u << (macVk & 7)));
    mem_.writeBytes(lm::KeyMap, keyMap_.data(), 16);
}

void Toolbox::postKeyDown(uint8_t ascii, uint8_t macKeyCode, uint16_t modifiers) {
    // Update Classic Mac 128-bit KeyMap in RAM (lm::KeyMap = 0x0174); 0xFF = text-only input (preserve KeyMap!)
    if (macKeyCode < 128) {
        setKeyMapBit(macKeyCode, true);
    }
    // Allow Cmd/Ctrl+L/A/C/X/V directly in native 68k MacWeb (URL bar, focused HTML inputs & page text selection)!
    if ((modifiers & 0x0100u) != 0 && webUsedInApp_) {
        uint8_t lo = (ascii >= 'A' && ascii <= 'Z') ? static_cast<uint8_t>(ascii + 32) : ascii;
        if (lo == 'l') {
            focusWebUrlBar(2);
            return;
        }
        if (webUrlFocused_) {
            if (lo == 'a' || lo == 'c' || lo == 'x' || lo == 'v') {
                handleWebUrlKey(ascii, modifiers);
                if (auto* fw = frontWindow()) fw->needsUpdate = true;
                mem_.markDisplayDirty();
                return;
            }
        } else if (web_.hasFocusedInput()) {
            if (lo == 'a') {
                if (!web_.handleKeyDown('a', (modifiers & 0x0200u) != 0, true)) {
                    web_.selectAllText();
                }
                webNeedsRepaint_ = true;
                if (auto* fw = frontWindow()) fw->needsUpdate = true;
                mem_.markDisplayDirty();
                return;
            }
            if (lo == 'c') {
                std::string s = web_.copyFocusedInput();
                if (!s.empty()) setHostClipboardText(s);
                return;
            }
            if (lo == 'x') {
                std::string s = web_.cutFocusedInput();
                if (!s.empty()) setHostClipboardText(s);
                webNeedsRepaint_ = true;
                if (auto* fw = frontWindow()) fw->needsUpdate = true;
                mem_.markDisplayDirty();
                return;
            }
            if (lo == 'v') {
                web_.pasteIntoFocusedInput(getHostClipboardText());
                webNeedsRepaint_ = true;
                if (auto* fw = frontWindow()) fw->needsUpdate = true;
                mem_.markDisplayDirty();
                return;
            }
        } else {
            if (lo == 'a') {
                web_.selectAllText();
                webNeedsRepaint_ = true;
                if (auto* fw = frontWindow()) fw->needsUpdate = true;
                mem_.markDisplayDirty();
                return;
            }
            if (lo == 'c' && web_.hasTextSelection()) {
                std::string s = web_.selectedText();
                if (!s.empty()) setHostClipboardText(s);
                return;
            }
        }
    }
    MacEvent ev;
    ev.what = keyDown;
    uint8_t evVk = (macKeyCode < 128) ? macKeyCode : 0u;
    ev.message = (static_cast<uint32_t>(evVk) << 8) | ascii;
    ev.when = ticks_;
    ev.where = mousePos_;
    ev.modifiers = modifiers | (mouseBtnDown_ ? 0 : 0x0080u);
    events_.push_back(ev);
}

void Toolbox::postKeyUp(uint8_t ascii, uint8_t macKeyCode, uint16_t modifiers) {
    if (macKeyCode < 128) {
        setKeyMapBit(macKeyCode, false);
    }
    MacEvent ev;
    ev.what = keyUp;
    uint8_t evVk = (macKeyCode < 128) ? macKeyCode : 0u;
    ev.message = (static_cast<uint32_t>(evVk) << 8) | ascii;
    ev.when = ticks_;
    ev.where = mousePos_;
    ev.modifiers = modifiers | (mouseBtnDown_ ? 0 : 0x0080u);
    events_.push_back(ev);
}

uint16_t Toolbox::resolveGetSetTrapKey(uint16_t op, uint16_t d0) const {
    if ((op & 0x0200u) != 0) {
        // _NGetTrapAddress / _NSetTrapAddress: bit 10 selects Toolbox (1) vs OS (0)
        bool isTool = (op & 0x0400u) != 0;
        return isTool ? static_cast<uint16_t>(0xA800u | (d0 & 0x03FFu))
                      : static_cast<uint16_t>(0xA000u | (d0 & 0x00FFu));
    }
    if (d0 >= 0xA000u) {
        return (d0 & 0x0800u) ? static_cast<uint16_t>(0xA800u | (d0 & 0x03FFu))
                              : static_cast<uint16_t>(0xA000u | (d0 & 0x00FFu));
    }
    // Legacy _GetTrapAddress (0xA146) / _SetTrapAddress (0xA047):
    // Trap numbers $00..$4F, $54, $57 are OS traps; all others are Toolbox traps
    bool isOS = (d0 < 0x50u) || (d0 == 0x54u) || (d0 == 0x57u);
    return isOS ? static_cast<uint16_t>(0xA000u | (d0 & 0x00FFu))
                : static_cast<uint16_t>(0xA800u | (d0 & 0x03FFu));
}

uint32_t Toolbox::romTrampolineForTrap(uint16_t fullOp) {
    return ROM_BASE + 0x10000u + static_cast<uint32_t>(fullOp & 0x0FFFu) * 4u;
}

void Toolbox::handleTrap(uint16_t op) {
    // Zero-allocation POD ring buffer for live 68000 debugger:
    // Deduplicate consecutive idle event-loop polling traps (including short multi-trap idle cycles
    // like _GetNextEvent + _WebPoll or _SystemTask + _GetNextEvent + _TickCount) with a live (xN) counter
    // so real traps stay visible and the debugger visibly ticks at 60 Hz!
    uint32_t trapPC = (cpu_.pc - 2) & 0x00FFFFFFu;
    auto isIdlePollTrap = [](uint16_t t) -> bool {
        return t == 0xA970u || t == 0xA860u || t == 0xA971u ||
               t == 0xA975u || t == 0xA9B4u || t == 0xAE08u || t == 0xA991u;
    };
    const bool idleTrap = isIdlePollTrap(op);
    if (!idleTrap) {
        lastActiveTrapPC_ = trapPC;
        lastActiveTrapOp_ = op;
    }
    bool mergedIdle = false;
    if (idleTrap && rawTrapCount_ > 0) {
        size_t scanLim = std::min<size_t>(rawTrapCount_, 4u);
        for (size_t back = 1; back <= scanLim; ++back) {
            auto& entry = rawTrapLog_[(rawTrapHead_ + kTrapLogCap - back) % kTrapLogCap];
            if (!isIdlePollTrap(entry.trap)) break;
            if (entry.trap == op && entry.pc == trapPC) {
                entry.count++;
                entry.seq = ++trapSeq_;
                trapLogDirty_ = true;
                mergedIdle = true;
                break;
            }
        }
    }
    if (!mergedIdle) {
        rawTrapLog_[rawTrapHead_] = {trapPC, op, 1u, ++trapSeq_};
        rawTrapHead_ = (rawTrapHead_ + 1) % kTrapLogCap;
        if (rawTrapCount_ < kTrapLogCap) rawTrapCount_++;
        trapLogDirty_ = true;
    }

    // Internal completion trap for synchronous 68k CDEF execution
    if (op == 0xAE7E && cdefDepth_ > 0) {
        cdefReturned_ = true;
        cpu_.requestYield();
        return;
    }

    // Internal completion trap for synchronous 68k Sound Manager dbhDoubleBack callback
    if (op == 0xAE7D && dbBackDepth_ > 0) {
        dbBackReturned_ = true;
        cpu_.requestYield();
        return;
    }

    // Internal completion trap for synchronous 68k Dialog userItem draw proc
    if (op == 0xAE7C && userItemDepth_ > 0) {
        userItemReturned_ = true;
        cpu_.requestYield();
        return;
    }

    // Internal completion trap for synchronous 68k custom MDEF invocation
    if (op == 0xAE7A && mdefDepth_ > 0) {
        mdefReturned_ = true;
        cpu_.requestYield();
        return;
    }

    // Internal completion trap for PPC -> 68k Mixed Mode bridge calls
    if (op == 0xAE7B && mixedModeDepth_ > 0) {
        mixedModeReturned_ = true;
        cpu_.requestYield();
        return;
    }

    // Internal completion trap for synchronous 68k Control Manager actionProc callbacks
    if (op == 0xAE79 && actionDepth_ > 0) {
        actionReturned_ = true;
        cpu_.requestYield();
        return;
    }

    // Internal completion trap for synchronous 68k Time Manager tmAddr callbacks
    if (op == 0xAE78 && tmDepth_ > 0) {
        tmReturned_ = true;
        cpu_.requestYield();
        return;
    }

    // Internal completion trap for synchronous 68k custom WDEF execution
    if (op == 0xAE77 && wdefDepth_ > 0) {
        wdefReturned_ = true;
        cpu_.requestYield();
        return;
    }

    // Internal completion trap for synchronous 68k AppleEvent handler callbacks
    if (op == 0xAE76 && aeDepth_ > 0) {
        aeReturned_ = true;
        cpu_.requestYield();
        return;
    }

    // Internal completion trap for synchronous 68k Notification Manager nmResp callbacks
    if (op == 0xAE75 && nmDepth_ > 0) {
        nmReturned_ = true;
        cpu_.requestYield();
        return;
    }

    // Internal completion trap for synchronous 68k custom LDEF execution
    if (op == 0xAE74 && ldefDepth_ > 0) {
        ldefReturned_ = true;
        cpu_.requestYield();
        return;
    }

    // Internal completion trap for synchronous register-based guest procs (VBL tasks, Shutdown procs)
    if (op == 0xAE73 && guestProcDepth_ > 0) {
        guestProcReturned_ = true;
        cpu_.requestYield();
        return;
    }

    // Reverse Mixed Mode (68k -> PPC): RoutineDescriptor (0xAAFE _MixedModeMagic)
    if (op == 0xAAFE && onInvokePPCDescriptor) {
        uint32_t rdAddr = trapPC;
        uint32_t retAddr = cpu_.pop32();
        uint32_t ppcArgs[8] = {cpu_.d[0], cpu_.d[1], cpu_.a[0], cpu_.a[1], 0, 0, 0, 0};
        uint32_t res = 0;
        if (onInvokePPCDescriptor(rdAddr, ppcArgs, 4, res)) {
            cpu_.d[0] = res;
        }
        cpu_.pc = retAddr & 0x00FFFFFFu;
        return;
    }

    // Reset _TickCount spin-wait counter whenever the app performs real work
    if (op != 0xA975 && op != 0xA972 && op != 0xA973 && op != 0xA974 && op != 0xA976 && op != 0xA977) {
        consecutiveTickPolls_ = 0;
    }

    // Internal completion trap for _LoadSeg when _GetResource (0xA9A0) is patched (e.g. Shufflepuck Café)
    if (op == 0xAE7F && pendingLoadSeg_.active) {
        PendingLoadSeg pl = pendingLoadSeg_;
        pendingLoadSeg_.active = false;
        uint32_t codeHandle = cpu_.pop32();
        uint16_t entryOffset = pl.fromJT ? mem_.read16(pl.jtEntry) : 0;
        uint32_t codeAddr = finalizeLoadedCodeSegment(pl.segID, codeHandle);
        if (codeAddr) {
            cpu_.pc = pl.fromJT ? (codeAddr + entryOffset) : (pl.callerPC & 0x00FFFFFFu);
        } else {
            cpu_.halted = true;
            if (cpu_.lastError.empty()) {
                cpu_.lastError = "LoadSeg failed for CODE " + std::to_string(pl.segID);
            }
        }
        return;
    }

    // If invoked via our synthetic ROM trap trampoline table (ROM_BASE + 0x10000..0x13FFF)
    // by an app doing _GetTrapAddress + JSR/JMP (A0), bypass patchedTraps_ (preventing infinite
    // recursion), pop the saved return address from stack, run HLE, and jump back to it!
    bool viaRomTrampoline = (trapPC >= ROM_BASE + 0x10000u && trapPC < ROM_BASE + 0x14000u);
    uint32_t savedTrampRet = 0;

    // Dispatch installed runtime patches (_SetTrapAddress / _NSetTrapAddress) when NOT in ROM trampoline!
    if (!viaRomTrampoline && !patchedTraps_.empty()) {
        uint16_t canonKey = (op & 0x0800u) ? static_cast<uint16_t>(op & 0xFBFFu)
                                           : static_cast<uint16_t>(op & 0xF0FFu);
        auto pit = patchedTraps_.find(canonKey);
        if (pit != patchedTraps_.end() && pit->second != 0) {
            if ((op & 0x0800u) != 0) {
                // Toolbox trap: push return address unless auto-pop bit (0x0400) is set
                if ((op & 0x0400u) == 0) cpu_.push32(cpu_.pc);
            } else {
                // OS trap: push return address and pass trap word in D1 (per Inside Macintosh)
                cpu_.push32(cpu_.pc);
                cpu_.d[1] = op;
            }
            cpu_.pc = pit->second & 0x00FFFFFFu;
            return;
        }
    }

    // OS Traps: bit 11 == 0 (0xA000..0xA7FF) — register-based, set 68k CCR (TST.W/L D0) on return!
    if ((op & 0x0800) == 0) {
        if (viaRomTrampoline) {
            savedTrampRet = cpu_.pop32();
        }
        if (!handleOSTrap(op)) {
            cpu_.d[0] = 0; // Safe noErr fallback for unhandled register-based OS traps
        }
        // Real Mac OS 68k OS Trap Dispatcher sets CCR from D0 (N/Z updated, V/C cleared, X preserved)!
        uint16_t base = op & 0xF0FFu;
        bool isSizeTrap = (base == 0xA01C || base == 0xA01D || base == 0xA021 || base == 0xA025 ||
                           base == 0xA04C || base == 0xA04D || base == 0xA061 || base == 0xA062 ||
                           base == 0xA065 || base == 0xA03B || base == 0xA055);
        bool preserveCCR = (base == 0xA05D || op == 0xA193); // SwapMMUMode / Microseconds
        if (!preserveCCR) {
            cpu_.setNZ(cpu_.d[0], isSizeTrap ? 4 : 2);
        }
        if (viaRomTrampoline && !cpu_.halted && cpu_.pc == ((trapPC + 2) & 0x00FFFFFFu)) {
            cpu_.pc = savedTrampRet & 0x00FFFFFFu;
        }
        return;
    } else {
        if (viaRomTrampoline) {
            savedTrampRet = cpu_.pop32();
            trampolineReturnPC_ = savedTrampRet & 0x00FFFFFFu;
        } else {
            trampolineReturnPC_ = 0;
        }
        // Keep resLoadEnabled_ synced with low-mem ResLoad ($0A5E) (THINK C sets ST $0A5E directly!)
        resLoadEnabled_ = (mem_.read8(0x0A5Eu) != 0);
        bool handled = handleQuickDrawTrap(op) ||
                       handleWindowTrap(op) ||
                       handleMenuTrap(op) ||
                       handleEventTrap(op) ||
                       handleResourceTrap(op) ||
                       handleControlDialogTrap(op) ||
                       handleUtilityTrap(op);
        trampolineReturnPC_ = 0;
        if (handled) {
            if (viaRomTrampoline && !cpu_.halted && cpu_.pc == ((trapPC + 2) & 0x00FFFFFFu)) {
                cpu_.pc = savedTrampRet & 0x00FFFFFFu;
            }
            return;
        }
    }

    // Unimplemented Pascal-stack Toolbox trap (0xA800..0xAFFF): halting cleanly prevents
    // silent stack misalignment and infinite hangs!
    char buf[96];
    std::snprintf(buf, sizeof(buf), "Unimplemented Toolbox trap $%04X (%s) at $%06X",
                  op, trapName(op), trapPC);
    cpu_.lastError = buf;
    cpu_.halted = true;
}

bool Toolbox::handleOSTrap(uint16_t op) {
    uint16_t base = op & 0xF0FFu; // Mask out OS trap modifier bits (9=clear, 10=sys)
    bool clear = (op & 0x0200) != 0;

    // Device Manager driver open/close (ioNamePtr starting with '.' or negative driver refNum)
    if (base == 0xA000 && (op & 0x0200u) == 0) {
        uint32_t pb = cpu_.a[0] & 0x00FFFFFFu;
        if (pb) {
            uint32_t namePtr = mem_.read32(pb + 18) & 0x00FFFFFFu;
            if (namePtr && mem_.read8(namePtr) > 0 && mem_.read8(namePtr + 1) == '.') {
                std::string drv = mem_.readPString(namePtr);
                std::string low = drv;
                for (char& ch : low) {
                    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + 32);
                }
                int16_t refNum = -4; // default (.Sound)
                if (low == ".print")      refNum = -3;
                else if (low == ".sound") refNum = -4;
                else if (low == ".ain")   refNum = -6;
                else if (low == ".aout")  refNum = -7;
                else if (low == ".bin")   refNum = -8;
                else if (low == ".bout")  refNum = -9;
                else if (low == ".ipp")   refNum = -10;
                else if (low == ".atp")   refNum = -11;
                else if (low == ".mpp")   refNum = -12;
                else if (low == ".xpp")   refNum = -41;
                else if (low == ".display_video" || low.rfind(".display", 0) == 0 || low.rfind(".video", 0) == 0) refNum = -49;
                mem_.write16(pb + 24, static_cast<uint16_t>(refNum));
                mem_.write16(pb + 16, 0);
                cpu_.d[0] = 0;
                return true;
            }
        }
    } else if (base == 0xA001) {
        uint32_t pb = cpu_.a[0] & 0x00FFFFFFu;
        if (pb && static_cast<int16_t>(mem_.read16(pb + 24)) < 0) {
            mem_.write16(pb + 16, 0);
            cpu_.d[0] = 0;
            return true;
        }
    }

    // Delegate File Manager & HFS/FSDispatch OS traps to Virtual HFS (MacVFS)
    if (vfs_.handleOSTrap(op, cpu_, mem_)) {
        return true;
    }

    switch (base) {
        case 0xA002: { // Device Manager _Read for negative driver refNums (e.g. .AIn=-6, .BIn=-8)
            uint32_t pb = cpu_.a[0] & 0x00FFFFFFu;
            if (pb) {
                mem_.write32(pb + 40, 0u); // ioActCount = 0 bytes pending on idle serial port
                mem_.write16(pb + 16, 0u); // ioResult = noErr
            }
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA003: { // Device Manager _Write / _Write,ASYNC (e.g. .Sound ioRefNum == -4 for Shufflepuck Café!)
            uint32_t pb = cpu_.a[0] & 0x00FFFFFFu;
            bool isAsync = (op & 0x0400u) != 0;
            if (pb) {
                int16_t refNum = static_cast<int16_t>(mem_.read16(pb + 24));
                uint32_t bufPtr = mem_.read32(pb + 32) & 0x00FFFFFFu;
                uint32_t reqCnt = mem_.read32(pb + 36);
                bool startedAudio = false;
                if (refNum == -4 && audio_ && bufPtr && bufPtr < RAM_SIZE && reqCnt > 0) {
                    uint32_t clamped = std::min<uint32_t>(reqCnt, std::min<uint32_t>(RAM_SIZE - bufPtr, 2u * 1024u * 1024u));
                    std::vector<uint8_t> buf(clamped);
                    mem_.readBytes(bufPtr, buf.data(), clamped);
                    startedAudio = audio_->playSoundDriverBuffer(buf.data(), buf.size());
                }
                mem_.write32(pb + 40, reqCnt); // ioActCount
                if (isAsync && startedAudio && audio_ && audio_->isChannelBusy(MacAudio::SOUND_DRIVER_CHANNEL)) {
                    mem_.write16(pb + 16, 1); // ioResult = inProgress (cleared to 0 when playback finishes)
                    soundDriverAsyncPB_ = pb;
                } else {
                    mem_.write16(pb + 16, 0); // ioResult = noErr
                }
            }
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA006: { // Device Manager _KillIO (stops .Sound ioRefNum == -4)
            uint32_t pb = cpu_.a[0] & 0x00FFFFFFu;
            if (pb) {
                int16_t refNum = static_cast<int16_t>(mem_.read16(pb + 24));
                if (refNum == -4) {
                    if (audio_) audio_->stopChannel(MacAudio::SOUND_DRIVER_CHANNEL);
                    if (soundDriverAsyncPB_) {
                        mem_.write16(soundDriverAsyncPB_ + 16, 0);
                        soundDriverAsyncPB_ = 0;
                    }
                }
                mem_.write16(pb + 16, 0); // ioResult = noErr
            }
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA01C: // _FreeMem
            cpu_.d[0] = mem_.freeMem();
            return true;
        case 0xA01D: // _MaxMem
            cpu_.d[0] = mem_.maxBlock();
            cpu_.a[0] = 0;
            return true;
        case 0xA01E: // _NewPtr
            cpu_.a[0] = mem_.newPtr(cpu_.d[0], clear);
            cpu_.d[0] = static_cast<uint32_t>(static_cast<int32_t>(mem_.lastMemErr()));
            return true;
        case 0xA01F: // _DisposPtr
            mem_.disposePtr(cpu_.a[0]);
            cpu_.d[0] = 0;
            return true;
        case 0xA021: // _GetPtrSize
            cpu_.d[0] = mem_.getPtrSize(cpu_.a[0]);
            return true;
        case 0xA022: // _NewHandle
            cpu_.a[0] = mem_.newHandle(cpu_.d[0], clear);
            cpu_.d[0] = static_cast<uint32_t>(static_cast<int32_t>(mem_.lastMemErr()));
            return true;
        case 0xA023: // _DisposHandle
            mem_.disposeHandle(cpu_.a[0]);
            cpu_.d[0] = 0;
            return true;
        case 0xA024: // _SetHandleSize
            cpu_.d[0] = mem_.setHandleSize(cpu_.a[0], cpu_.d[0]) ? 0 : static_cast<uint32_t>(-108);
            return true;
        case 0xA025: // _GetHandleSize
            cpu_.d[0] = mem_.getHandleSize(cpu_.a[0]);
            return true;
        case 0xA029: // _HLock
            mem_.hLock(cpu_.a[0]);
            cpu_.d[0] = 0;
            return true;
        case 0xA02A: // _HUnlock
            mem_.hUnlock(cpu_.a[0]);
            cpu_.d[0] = 0;
            return true;
        case 0xA02E: // _BlockMove
            mem_.blockMove(cpu_.a[0], cpu_.a[1], cpu_.d[0]);
            cpu_.d[0] = 0;
            return true;
        case 0xA02F: { // _PostEvent (0xA02F) / _PPostEvent (0xA12F)
            MacEvent ev;
            ev.what = static_cast<uint16_t>(cpu_.a[0] & 0xFFFF);
            ev.message = cpu_.d[0];
            ev.when = ticks_;
            ev.where = mousePos_;
            ev.modifiers = curModifiers_;
            // Allocate/recycle a live 22-byte Mac OS EvQEl in RAM so _PPostEvent (0xA12F) callers
            // (e.g. DinoPark Tycoon) can mutate evtQWhere (+16) / evtQModifiers (+20) before WaitNextEvent!
            uint32_t& slot = evQElPool_[evQElCursor_ % evQElPool_.size()];
            evQElCursor_ = (evQElCursor_ + 1) % evQElPool_.size();
            if (!slot) slot = mem_.newPtr(24, true);
            if (slot) {
                mem_.write32(slot + 0, 0);
                mem_.write16(slot + 4, 4); // evType
                mem_.write16(slot + 6, ev.what);
                mem_.write32(slot + 8, ev.message);
                mem_.write32(slot + 12, ev.when);
                mem_.writePoint(slot + 16, ev.where);
                mem_.write16(slot + 20, ev.modifiers);
                ev.evQElPtr = slot;
            }
            events_.push_back(ev);
            if ((op & 0x0100u) != 0) cpu_.a[0] = ev.evQElPtr;
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA05C: // _MemoryDispatch (HoldMemory/UnholdMemory/LockMemory/UnlockMemory/GetPhysical)
            cpu_.d[0] = 0;
            return true;
        case 0xA032: // _FlushEvents
            events_.clear();
            cpu_.d[0] = 0;
            return true;
        case 0xA033:   // _VInstall(A0 = VBLTaskPtr) -> D0 = OSErr
        case 0xA06F: { // _SlotVInstall(A0 = VBLTaskPtr, D0.W = theSlot) -> D0 = OSErr
            uint32_t tp = cpu_.a[0] & 0x00FFFFFFu;
            int16_t slot = (base == 0xA06F) ? static_cast<int16_t>(cpu_.d[0] & 0xFFFFu) : static_cast<int16_t>(-1);
            int16_t err = 0;
            if (!tp || tp + 14u > RAM_SIZE) {
                err = -2; // vTypErr
            } else if (static_cast<int16_t>(mem_.read16(tp + 4)) != 1 /*vType*/) {
                err = -2; // vTypErr
            } else {
                bool present = false;
                for (const auto& e : vblTasks_) {
                    if (e.taskPtr == tp) { present = true; break; }
                }
                if (!present) vblTasks_.push_back({tp, slot});
                syncVBLQueueHeader();
            }
            cpu_.d[0] = static_cast<uint32_t>(static_cast<int32_t>(err));
            return true;
        }
        case 0xA034:   // _VRemove(A0 = VBLTaskPtr) -> D0 = OSErr
        case 0xA070: { // _SlotVRemove(A0 = VBLTaskPtr, D0.W = theSlot) -> D0 = OSErr
            uint32_t tp = cpu_.a[0] & 0x00FFFFFFu;
            auto it = std::find_if(vblTasks_.begin(), vblTasks_.end(),
                                   [tp](const VBLTaskEntry& e) { return e.taskPtr == tp; });
            int16_t err = 0;
            if (it == vblTasks_.end()) {
                err = -1; // qErr
            } else {
                vblTasks_.erase(it);
                if (tp + 4u <= RAM_SIZE) mem_.write32(tp + 0, 0); // clear qLink
                syncVBLQueueHeader();
            }
            cpu_.d[0] = static_cast<uint32_t>(static_cast<int32_t>(err));
            return true;
        }
        case 0xA036: // _MoreMasters (OS trap)
            cpu_.d[0] = 0;
            return true;
        case 0xA085: { // _PMgrOp (0xA085) / IdleUpdate (0xA285) / IdleState (0xA485) / SerialPower (0xA685)
            uint16_t mod = op & 0x0600u;
            if (mod == 0x0200u) { // IdleUpdate() -> D0 = Ticks
                lastIdleUpdateTick_ = ticks_;
                cpu_.d[0] = ticks_;
                return true;
            }
            if (mod == 0x0400u) { // IdleState: D0 = -1 GetCPUSpeed, 0 EnableIdle, 1 DisableIdle
                int8_t s = static_cast<int8_t>(cpu_.d[0] & 0xFFu);
                if (s == -1) {
                    cpu_.d[0] = (isSpeedUnlocked() || turboSpeed_) ? 33u : 16u; // CPU speed in MHz
                } else {
                    if (s == 0) cpuIdleEnabled_ = true;
                    else if (s == 1) cpuIdleEnabled_ = false;
                    cpu_.d[0] = 0;
                }
                return true;
            }
            if (mod == 0x0600u) { // SerialPower: D0.B = 0x04/0x05 AOn, 0x00 BOn, 0x84 AOff, 0x80 BOff
                uint8_t c = static_cast<uint8_t>(cpu_.d[0] & 0xFFu);
                if (c == 0x04u || c == 0x05u) serialPowerA_ = true;
                else if (c == 0x00u) serialPowerB_ = true;
                else if (c == 0x84u) serialPowerA_ = false;
                else if (c == 0x80u) serialPowerB_ = false;
                cpu_.d[0] = 0;
                return true;
            }
            // PMgrOp(A0 = PMgrPBRec: pmCommand(2), pmLength(2), pmSBuffer(4), pmRBuffer(4), pmData(4))
            uint32_t pb = cpu_.a[0] & 0x00FFFFFFu;
            if (pb && pb + 16u <= RAM_SIZE) {
                uint16_t cmd = mem_.read16(pb + 0);
                uint32_t rBuf = mem_.read32(pb + 8) & 0x00FFFFFFu;
                switch (cmd) {
                    case 0x68: // batteryRead -> status, power, temperature
                    case 0x69: // batteryNow
                        if (rBuf && rBuf + 3u <= RAM_SIZE) {
                            mem_.write8(rBuf + 0, 0x01u); // chargerConnected (desktop AC power)
                            mem_.write8(rBuf + 1, 0xFFu); // full battery level
                            mem_.write8(rBuf + 2, 0x80u); // nominal temperature
                        }
                        mem_.write16(pb + 2, 3u);
                        break;
                    case 0x58: // modemRead -> modem status byte (no internal modem installed)
                        if (rBuf && rBuf < RAM_SIZE) mem_.write8(rBuf, 0x00u);
                        mem_.write16(pb + 2, 1u);
                        break;
                    default:
                        mem_.write16(pb + 2, 0u);
                        break;
                }
            }
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA08A: { // _SleepQInstall (0xA28A) / _SleepQRemove (0xA48A): A0 = SleepQRecPtr
            uint32_t rec = cpu_.a[0] & 0x00FFFFFFu;
            auto it = std::find(sleepQueue_.begin(), sleepQueue_.end(), rec);
            if ((op & 0x0400u) != 0) {
                if (it != sleepQueue_.end()) sleepQueue_.erase(it);
            } else if (rec && it == sleepQueue_.end()) {
                sleepQueue_.push_back(rec);
            }
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA09E: { // _PowerDispatch: D0.W = selector (high word = optional byte param)
            uint16_t sel = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
            uint8_t param = static_cast<uint8_t>((cpu_.d[0] >> 16) & 0xFFu);
            switch (sel) {
                case 0x0000: cpu_.d[0] = 0x0000002Fu; break;        // PMSelectorCount
                case 0x0001: cpu_.d[0] = 0x00000000u; break;        // PMFeatures
                case 0x0002: cpu_.d[0] = sleepTimeout_; break;      // GetSleepTimeout
                case 0x0003: sleepTimeout_ = param; cpu_.d[0] = 0; break; // SetSleepTimeout
                case 0x0004: cpu_.d[0] = hardDiskTimeout_; break;   // GetHardDiskTimeout
                case 0x0005: hardDiskTimeout_ = param; cpu_.d[0] = 0; break; // SetHardDiskTimeout
                case 0x0006: cpu_.d[0] = 1u; break;                 // HardDiskPowered
                default:     cpu_.d[0] = 0u; break;
            }
            return true;
        }
        case 0xA058: { // _InsTime (0xA058) / _InsXTime (0xA458): A0 = tmTaskPtr
            uint32_t ptr = cpu_.a[0] & 0x00FFFFFFu;
            bool isExt = (op & 0x0400u) != 0;
            if (ptr != 0 && ptr + 14u <= RAM_SIZE) {
                uint16_t qType = mem_.read16(ptr + 4) & static_cast<uint16_t>(~0x8000u);
                mem_.write16(ptr + 4, qType);
                mem_.write32(ptr + 10, 0); // tmCount = 0
                if (isExt && ptr + 22u <= RAM_SIZE) {
                    mem_.write32(ptr + 14, 0); // tmWakeUp = 0
                }
                bool found = false;
                for (auto& t : tmTasks_) {
                    if (t.taskPtr == ptr) {
                        t.extended = isExt;
                        t.active = false;
                        t.remainingUs = 0;
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    tmTasks_.push_back({ptr, isExt, false, false, 0});
                }
            }
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA05A: { // _PrimeTime: A0 = tmTaskPtr, D0 = count (>0 ms, <0 us)
            uint32_t ptr = cpu_.a[0] & 0x00FFFFFFu;
            int32_t count = static_cast<int32_t>(cpu_.d[0]);
            if (ptr != 0 && ptr + 14u <= RAM_SIZE) {
                TimeMgrTask* task = nullptr;
                for (auto& t : tmTasks_) {
                    if (t.taskPtr == ptr) { task = &t; break; }
                }
                if (!task) {
                    tmTasks_.push_back({ptr, false, false, false, 0});
                    task = &tmTasks_.back();
                }
                bool inMicros = (count < 0);
                int64_t delayUs = inMicros ? -static_cast<int64_t>(count)
                                           : static_cast<int64_t>(count) * 1000LL;
                if (task->extended && task->remainingUs < 0) {
                    // Drift-free periodic InsXTime re-prime
                    task->remainingUs = std::max<int64_t>(1, task->remainingUs + delayUs);
                } else {
                    task->remainingUs = std::max<int64_t>(0, delayUs);
                }
                task->primedInMicros = inMicros;
                task->active = true;
                uint16_t qType = mem_.read16(ptr + 4) | 0x8000u;
                mem_.write16(ptr + 4, qType);
                mem_.write32(ptr + 10, static_cast<uint32_t>(count));
            }
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA059: { // _RmvTime: A0 = tmTaskPtr -> writes remaining tmCount (+10), clears active bit
            uint32_t ptr = cpu_.a[0] & 0x00FFFFFFu;
            if (ptr != 0 && ptr + 14u <= RAM_SIZE) {
                int32_t remCount = 0;
                for (auto it = tmTasks_.begin(); it != tmTasks_.end(); ++it) {
                    if (it->taskPtr == ptr) {
                        if (it->active && it->remainingUs > 0) {
                            remCount = it->primedInMicros
                                ? static_cast<int32_t>(-it->remainingUs)
                                : static_cast<int32_t>((it->remainingUs + 999) / 1000);
                        }
                        tmTasks_.erase(it);
                        break;
                    }
                }
                uint16_t qType = mem_.read16(ptr + 4) & static_cast<uint16_t>(~0x8000u);
                mem_.write16(ptr + 4, qType);
                mem_.write32(ptr + 10, static_cast<uint32_t>(remCount));
            }
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA05E: { // _NMInstall(A0 = NMRecPtr) -> D0.W = OSErr
            uint32_t ptr = cpu_.a[0] & 0x00FFFFFFu;
            if (!ptr || ptr + 36u > RAM_SIZE) {
                cpu_.d[0] = static_cast<uint32_t>(static_cast<uint16_t>(-50)); // paramErr
                return true;
            }
            mem_.write16(ptr + 4, 8); // nmType = 8
            uint32_t nmSound = mem_.read32(ptr + 20);
            uint32_t nmStr   = mem_.read32(ptr + 24) & 0x00FFFFFFu;
            uint32_t nmResp  = mem_.read32(ptr + 28);
            if (nmSound == 0xFFFFFFFFu) {
                beepPending_ = true;
            } else if (nmSound != 0 && audio_) {
                uint32_t sp = mem_.derefHandle(nmSound);
                uint32_t sz = mem_.getHandleSize(nmSound);
                if (sp && sz > 0 && sz <= 4u * 1024u * 1024u) {
                    std::vector<uint8_t> sbuf(sz);
                    mem_.readBytes(sp, sbuf.data(), sz);
                    audio_->playSndResource(sbuf.data(), sbuf.size(), 0);
                }
            }
            std::string msg = (nmStr != 0 && nmStr < RAM_SIZE) ? mem_.readPString(nmStr) : "";
            if (!msg.empty()) lastNotificationText_ = msg;

            bool exists = false;
            for (auto& e : nmQueue_) {
                if (e.recPtr == ptr) {
                    e.respProc = nmResp;
                    e.message = msg;
                    e.fired = false;
                    exists = true;
                    break;
                }
            }
            if (!exists) {
                nmQueue_.push_back({ptr, nmResp, msg, false});
            }
            cpu_.d[0] = 0; // noErr
            return true;
        }
        case 0xA05F: { // _NMRemove(A0 = NMRecPtr) -> D0.W = OSErr
            uint32_t ptr = cpu_.a[0] & 0x00FFFFFFu;
            if (!ptr) {
                cpu_.d[0] = static_cast<uint32_t>(static_cast<uint16_t>(-50)); // paramErr
                return true;
            }
            bool removed = false;
            for (auto it = nmQueue_.begin(); it != nmQueue_.end(); ++it) {
                if (it->recPtr == ptr) {
                    nmQueue_.erase(it);
                    removed = true;
                    break;
                }
            }
            cpu_.d[0] = removed ? 0u : static_cast<uint32_t>(static_cast<uint16_t>(-1)); // qErr
            return true;
        }
        case 0xA03B: { // _Delay(A0=numTicks) -> D0=finalTicks
            uint32_t delayTicks = cpu_.a[0];
            if (delayTicks > 0) {
                ticks_ += std::min<uint32_t>(delayTicks, 600u);
                mem_.write32(lm::Ticks, ticks_);
                idleYieldFrame_ = true;
                cpu_.requestYield();
            }
            cpu_.d[0] = ticks_;
            return true;
        }
        case 0xA061: // _MaxBlock -> D0
            cpu_.d[0] = mem_.maxBlock();
            return true;
        case 0xA063: // _MaxApplZone
            cpu_.d[0] = 0;
            return true;
        case 0xA069: // _HGetState
            cpu_.d[0] = mem_.hGetState(cpu_.a[0]);
            return true;
        case 0xA06A: // _HSetState
            mem_.hSetState(cpu_.a[0], static_cast<uint8_t>(cpu_.d[0] & 0xFF));
            cpu_.d[0] = 0;
            return true;
        case 0xA090: { // _SysEnvirons
            uint32_t rec = cpu_.a[0];
            if (rec) {
                mem_.write16(rec + 0, 2);      // environsVersion
                mem_.write16(rec + 2, qd_.colorMode() ? 6 : 4); // envMacII (6) vs envMacPlus (4)
                mem_.write16(rec + 4, 0x0755); // Mac OS 7.5.5
                mem_.write16(rec + 6, qd_.colorMode() ? 3 : 1); // env68020 (3) on Mac II, env68000 (1) on Mac Plus
                mem_.write8(rec + 8, 0);       // hasFPU = false
                mem_.write8(rec + 9, qd_.colorMode() ? 1 : 0); // hasColorQD
                mem_.write16(rec + 10, 1);     // keyBoardType
                mem_.write16(rec + 12, 0);     // atDrvrVersNum
                mem_.write16(rec + 14, static_cast<uint16_t>(-32767)); // sysVRefNum (System Folder WD)
            }
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA0AD: { // _Gestalt
            uint32_t sel = cpu_.d[0];
            uint32_t resp = 0;
            bool known = true;
            if (sel == fourCC("sysv")) resp = 0x0755; // Mac OS 7.5.5
            else if (sel == fourCC("mach")) resp = qd_.colorMode() ? 6u : 4u; // Mac II / Mac Plus
            else if (sel == fourCC("proc")) resp = qd_.colorMode() ? 3u : 1u; // 68020 / 68000
            else if (sel == fourCC("qd  ") || sel == fourCC("qdrw")) resp = qd_.colorMode() ? 0x00000220u : 0u; // 32-Bit Color QuickDraw 1.2!
            else if (sel == fourCC("fold")) resp = 0x00000001u; // gestaltFindFolderPresent
            else if (sel == fourCC("alis")) resp = 0x00000001u; // gestaltAliasMgrPresent
            else if (sel == fourCC("aevt")) resp = 0x00000001u; // gestaltAppleEventsPresent
            else if (sel == fourCC("help")) resp = 0x00000001u; // gestaltHelpMgrPresent
            else if (sel == fourCC("evnt")) resp = 0x00000001u;
            else if (sel == fourCC("font")) resp = 0x00000001u;
            else if (sel == fourCC("lram")) resp = RAM_SIZE;
            else if (sel == fourCC("ram ")) resp = RAM_SIZE;
            else if (sel == fourCC("fpu ")) resp = 0u; // No FPU -> use SANE
            else if (sel == fourCC("snd ")) resp = 0x00000003u; // Stereo + mixing
            else if (sel == fourCC("os  ")) resp = 0x0000001Fu; // SysZoneGrowable + TempMem + LaunchControl
            else if (sel == fourCC("vm  ")) resp = 0u; // No virtual memory
            else if (sel == fourCC("addr")) resp = 0x00000007u; // 32-bit addressing active & capable
            else if (sel == fourCC("fs  ")) resp = 0x00000007u; // Full HFS + FSSpec
            else if (sel == fourCC("kbd ")) resp = 1u;
            else if (sel == fourCC("vers")) resp = 1u; // gestaltVersion
            else if (sel == fourCC("tmgr")) resp = 3u; // gestaltExtendedTimeMgr
            else if (sel == fourCC("stdf")) resp = 1u; // gestaltStandardFile58
            else if (sel == fourCC("te  ")) resp = 5u; // gestaltTE5
            else if (sel == fourCC("dply")) resp = 0x00000007u; // gestaltDisplayMgrPresent + switching + notifies
            else if (sel == fourCC("dplv")) resp = 0x00020000u; // Display Manager 2.0
            else if (sel == fourCC("drag")) resp = 0x00000007u; // gestaltDragMgrPresent + FloatingWind + PPCDragLib
            else if (sel == fourCC("exmn")) resp = 0x00000001u; // Extensions Manager present
            else if (sel == fourCC("sdev")) resp = 0x00000001u; // gestaltControlStripExists
            else if (sel == fourCC("qtim")) resp = 0x02508000u; // QuickTime 2.5.0
            else if (sel == fourCC("edtn")) resp = 0x00000001u; // Edition Manager present
            else if (sel == fourCC("thds")) resp = 0x00000001u; // Threads Manager present
            else if (sel == fourCC("tsmv")) resp = 0x00000150u; // Text Services Manager 1.5 (Mac OS 7.5.5)
            else if (sel == fourCC("atlk")) resp = 0x0000003Au; // AppleTalk v58 (Mac OS 7.5.5)
            else if (sel == fourCC("ctbv")) resp = 0x00000110u; // Communications Toolbox v1.1
            else if (sel == fourCC("pop!")) resp = 1u; // gestaltPopupAttr
            else if (sel == fourCC("icon")) resp = 1u; // gestaltIconUtilitiesPresent
            else if (sel == fourCC("rsrc")) resp = 1u; // gestaltPartialRsrcs
            else if (sel == fourCC("ditl")) resp = 1u; // gestaltDITLExtPresent
            else if (sel == fourCC("nmgr")) resp = 1u; // gestaltNotificationPresent
            else if (sel == fourCC("ser ")) resp = 0u;
            else if (sel == fourCC("powr")) resp = 0x00000013u; // PMgrExists | PMgrCPUIdle | PMgrDispatchExists
            else if (sel == fourCC("ttsc")) resp = 0x00000001u; // gestaltSpeechMgrPresent
            else if (sel == fourCC("pgsz")) resp = 4096u;       // logical page size
            else if (sel == fourCC("vmm ")) resp = 0u;          // Virtual Memory off
            else if (sel == fourCC("hres")) resp = (mem_.screenWidth() << 16) | (mem_.screenHeight() & 0xFFFFu);
            else if (sel == fourCC("clk ")) resp = (isSpeedUnlocked() || turboSpeed_) ? 0xFFFFFFFFu : 16000000u;
            else known = false;
            cpu_.a[0] = resp;
            cpu_.d[0] = known ? 0u : static_cast<uint32_t>(-5551); // gestaltUndefSelectorErr
            return true;
        }
        case 0xA093: { // _Microseconds (0xA193) vs _NGetTrapAddress
            if (op == 0xA193) {
                auto nowUs = std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
                uint64_t u = static_cast<uint64_t>(nowUs);
                cpu_.d[0] = static_cast<uint32_t>((u >> 32) & 0xFFFFFFFFu);
                cpu_.a[0] = static_cast<uint32_t>(u & 0xFFFFFFFFu);
                return true;
            }
            [[fallthrough]];
        }
        case 0xA046: { // _GetTrapAddress / _NGetTrapAddress(D0=trapNum) -> A0=addr
            uint16_t tnum = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
            uint16_t fullOp = resolveGetSetTrapKey(op, tnum);
            auto pit = patchedTraps_.find(fullOp);
            if (pit != patchedTraps_.end() && pit->second != 0) {
                cpu_.a[0] = pit->second;
            } else if (fullOp == 0xA89F || std::strcmp(trapName(fullOp), "_UnknownTrap") == 0) {
                cpu_.a[0] = ROM_BASE + 0x1FFFCu; // _Unimplemented sentinel (contains RTS)!
            } else {
                // Points directly to our clean-room [0xAxxx, RTS] trampoline in synthetic ROM!
                cpu_.a[0] = romTrampolineForTrap(fullOp);
            }
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA047: // _SetTrapAddress / _NSetTrapAddress(A0=addr, D0=trapNum)
        case 0xA092: {
            uint16_t tnum = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
            uint16_t fullOp = resolveGetSetTrapKey(op, tnum);
            uint32_t addr = cpu_.a[0] & 0x00FFFFFFu;
            if (addr == 0 || addr == romTrampolineForTrap(fullOp) || addr == (ROM_BASE + 0x1FFFCu)) {
                patchedTraps_.erase(fullOp);
            } else {
                patchedTraps_[fullOp] = addr;
            }
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA055: // _StripAddress(D0) -> D0 (24-bit clean)
            cpu_.d[0] &= 0x00FFFFFFu;
            return true;
        case 0xA05D: // _SwapMMUMode(D0) -> D0 (previous mode = 1/32-bit clean or 0)
            cpu_.d[0] = 1;
            return true;
        case 0xA098: // _HWPriv / _FlushInstructionCache
        case 0xA02C: // _InitApplZone
        case 0xA02D: // _SetApplLimit
        case 0xA01B: // _SetZone
        case 0xA040: // _ReserveMem
            cpu_.d[0] = 0;
            return true;
        case 0xA049: // _HPurge
            mem_.hPurge(cpu_.a[0]);
            cpu_.d[0] = 0;
            return true;
        case 0xA04A: // _HNoPurge
            mem_.hNoPurge(cpu_.a[0]);
            cpu_.d[0] = 0;
            return true;
        case 0xA064: // _MoveHHi
            mem_.moveHHi(cpu_.a[0]);
            cpu_.d[0] = 0;
            return true;
        case 0xA01A: // _GetZone -> A0
            cpu_.a[0] = mem_.read32(lm::TheZone);
            cpu_.d[0] = 0;
            return true;
        case 0xA04C: // _CompactMem(D0=cbNeeded) -> D0=maxBlock
            cpu_.d[0] = mem_.compactMem(cpu_.d[0]);
            return true;
        case 0xA04D: // _PurgeMem(D0=cbNeeded) -> D0=maxBlock
            cpu_.d[0] = mem_.purgeMem(cpu_.d[0]);
            return true;
        case 0xA020: // _SetPtrSize(A0=ptr, D0=newSize)
            cpu_.d[0] = mem_.setPtrSize(cpu_.a[0], cpu_.d[0]) ? 0u : static_cast<uint32_t>(-108);
            return true;
        case 0xA02B: // _EmptyHandle(A0=h)
            mem_.emptyHandle(cpu_.a[0]);
            cpu_.d[0] = 0;
            return true;
        case 0xA027: // _ReallocHandle
            cpu_.d[0] = mem_.setHandleSize(cpu_.a[0], cpu_.d[0]) ? 0 : static_cast<uint32_t>(-108);
            return true;
        case 0xA066: // _NewEmptyHandle
            cpu_.a[0] = mem_.newEmptyHandle();
            cpu_.d[0] = 0;
            return true;
        case 0xA065: // _StackSpace -> D0
            cpu_.d[0] = (cpu_.a[7] > HEAP_END) ? (cpu_.a[7] - HEAP_END) : 0x4000u;
            return true;
        case 0xA039: // _ReadDateTime
            if (cpu_.a[0]) mem_.write32(cpu_.a[0], mem_.read32(lm::Time));
            cpu_.d[0] = 0;
            return true;
        case 0xA03C: { // _CmpString / _EqualString (bit 9 = marks/diac, bit 10 = case)
            uint16_t len1 = static_cast<uint16_t>((cpu_.d[0] >> 16) & 0xFFFF);
            uint16_t len2 = static_cast<uint16_t>(cpu_.d[0] & 0xFFFF);
            bool caseSens = (op & 0x0400) != 0;
            bool diacSens = (op & 0x0200) != 0;
            auto foldChar = [&](uint8_t c) -> uint8_t {
                if (!diacSens) {
                    if (c == 0x80 || c == 0x81 || c == 0xCB || c == 0xCC || c == 0xE5 || c == 0xE7) c = 'A';
                    else if (c == 0x87 || c == 0x88 || c == 0x89 || c == 0x8A || c == 0x8B || c == 0x8C) c = 'a';
                    else if (c == 0x82) c = 'C';
                    else if (c == 0x8D) c = 'c';
                    else if (c == 0x83 || c == 0xE6 || c == 0xE8 || c == 0xE9) c = 'E';
                    else if (c == 0x8E || c == 0x8F || c == 0x90 || c == 0x91) c = 'e';
                    else if (c == 0xEA || c == 0xEB || c == 0xEC || c == 0xED) c = 'I';
                    else if (c == 0x92 || c == 0x93 || c == 0x94 || c == 0x95) c = 'i';
                    else if (c == 0x84) c = 'N';
                    else if (c == 0x96) c = 'n';
                    else if (c == 0x85 || c == 0xCD || c == 0xEE || c == 0xEF || c == 0xF1) c = 'O';
                    else if (c == 0x97 || c == 0x98 || c == 0x99 || c == 0x9A || c == 0x9B) c = 'o';
                    else if (c == 0x86 || c == 0xF2 || c == 0xF3 || c == 0xF4) c = 'U';
                    else if (c == 0x9C || c == 0x9D || c == 0x9E || c == 0x9F) c = 'u';
                }
                if (!caseSens && c >= 'a' && c <= 'z') c = static_cast<uint8_t>(c - 32);
                return c;
            };
            bool eq = (len1 == len2);
            for (uint16_t i = 0; eq && i < len1; ++i) {
                uint8_t c1 = foldChar(mem_.read8((cpu_.a[0] & 0x00FFFFFFu) + i));
                uint8_t c2 = foldChar(mem_.read8((cpu_.a[1] & 0x00FFFFFFu) + i));
                if (c1 != c2) eq = false;
            }
            cpu_.d[0] = eq ? 0u : 1u;
            return true;
        }
        case 0xA050: { // _RelString (bit 9 = marks/diac, bit 10 = case) -> D0 = -1, 0, +1
            uint16_t len1 = static_cast<uint16_t>((cpu_.d[0] >> 16) & 0xFFFF);
            uint16_t len2 = static_cast<uint16_t>(cpu_.d[0] & 0xFFFF);
            bool caseSens = (op & 0x0400) != 0;
            bool diacSens = (op & 0x0200) != 0;
            auto foldChar = [&](uint8_t c) -> uint8_t {
                if (!diacSens) {
                    if (c == 0x80 || c == 0x81 || c == 0xCB || c == 0xCC || c == 0xE5 || c == 0xE7) c = 'A';
                    else if (c == 0x87 || c == 0x88 || c == 0x89 || c == 0x8A || c == 0x8B || c == 0x8C) c = 'a';
                    else if (c == 0x82) c = 'C';
                    else if (c == 0x8D) c = 'c';
                    else if (c == 0x83 || c == 0xE6 || c == 0xE8 || c == 0xE9) c = 'E';
                    else if (c == 0x8E || c == 0x8F || c == 0x90 || c == 0x91) c = 'e';
                    else if (c == 0xEA || c == 0xEB || c == 0xEC || c == 0xED) c = 'I';
                    else if (c == 0x92 || c == 0x93 || c == 0x94 || c == 0x95) c = 'i';
                    else if (c == 0x84) c = 'N';
                    else if (c == 0x96) c = 'n';
                    else if (c == 0x85 || c == 0xCD || c == 0xEE || c == 0xEF || c == 0xF1) c = 'O';
                    else if (c == 0x97 || c == 0x98 || c == 0x99 || c == 0x9A || c == 0x9B) c = 'o';
                    else if (c == 0x86 || c == 0xF2 || c == 0xF3 || c == 0xF4) c = 'U';
                    else if (c == 0x9C || c == 0x9D || c == 0x9E || c == 0x9F) c = 'u';
                }
                if (!caseSens && c >= 'a' && c <= 'z') c = static_cast<uint8_t>(c - 32);
                return c;
            };
            uint32_t p1 = cpu_.a[0] & 0x00FFFFFFu;
            uint32_t p2 = cpu_.a[1] & 0x00FFFFFFu;
            uint16_t minLen = std::min(len1, len2);
            int32_t cmp = 0;
            for (uint16_t i = 0; i < minLen; ++i) {
                uint8_t c1 = foldChar(mem_.read8(p1 + i));
                uint8_t c2 = foldChar(mem_.read8(p2 + i));
                if (c1 != c2) { cmp = (c1 < c2) ? -1 : 1; break; }
            }
            if (cmp == 0 && len1 != len2) cmp = (len1 < len2) ? -1 : 1;
            cpu_.d[0] = static_cast<uint32_t>(cmp);
            return true;
        }
        case 0xA054: { // _UprString (bit 9 = marks/diacSensitive: 0 strips diacritics, 1 keeps them)
            uint16_t len = static_cast<uint16_t>(cpu_.d[0] & 0xFFFF);
            bool keepDiac = (op & 0x0200) != 0;
            uint32_t p = cpu_.a[0] & 0x00FFFFFFu;
            for (uint16_t i = 0; i < len; ++i) {
                uint8_t c = mem_.read8(p + i);
                if (c >= 'a' && c <= 'z') {
                    mem_.write8(p + i, static_cast<uint8_t>(c - 32));
                } else if (c >= 0x80u) {
                    uint8_t out = c;
                    if (!keepDiac) {
                        if (c == 0x80 || c == 0x81 || c == 0x87 || c == 0x88 || c == 0x89 || c == 0x8A || c == 0x8B || c == 0x8C || c == 0xCB || c == 0xCC || c == 0xE5 || c == 0xE7) out = 'A';
                        else if (c == 0x82 || c == 0x8D) out = 'C';
                        else if (c == 0x83 || c == 0x8E || c == 0x8F || c == 0x90 || c == 0x91 || c == 0xE6 || c == 0xE8 || c == 0xE9) out = 'E';
                        else if (c == 0x92 || c == 0x93 || c == 0x94 || c == 0x95 || c == 0xEA || c == 0xEB || c == 0xEC || c == 0xED) out = 'I';
                        else if (c == 0x84 || c == 0x96) out = 'N';
                        else if (c == 0x85 || c == 0x97 || c == 0x98 || c == 0x99 || c == 0x9A || c == 0x9B || c == 0xCD || c == 0xEE || c == 0xEF || c == 0xF1) out = 'O';
                        else if (c == 0x86 || c == 0x9C || c == 0x9D || c == 0x9E || c == 0x9F || c == 0xF2 || c == 0xF3 || c == 0xF4) out = 'U';
                    } else {
                        if (c == 0x8A) out = 0x80;      // ä -> Ä
                        else if (c == 0x8C) out = 0x81; // å -> Å
                        else if (c == 0x8D) out = 0x82; // ç -> Ç
                        else if (c == 0x8E) out = 0x83; // é -> É
                        else if (c == 0x96) out = 0x84; // ñ -> Ñ
                        else if (c == 0x9A) out = 0x85; // ö -> Ö
                        else if (c == 0x9F) out = 0x86; // ü -> Ü
                    }
                    if (out != c) mem_.write8(p + i, out);
                }
            }
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA004: { // Device Manager _Control (Serial -6..-9, MacTCP .IPP -10, .Display_Video -49)
            uint32_t pb = cpu_.a[0] & 0x00FFFFFFu;
            int16_t err = 0;
            if (pb && pb + 28u <= RAM_SIZE) {
                int16_t refNum = static_cast<int16_t>(mem_.read16(pb + 24));
                uint16_t csCode = mem_.read16(pb + 26);
                if (refNum <= -6 && refNum >= -9) {
                    auto& sp = serialPorts_[(refNum == -8 || refNum == -9) ? 1 : 0];
                    if (csCode == 8) { // SerReset(configWord)
                        sp.baudConfig = mem_.read16(pb + 28);
                    } else if (csCode == 10 || csCode == 14) { // SerHShake
                        if (pb + 36u <= RAM_SIZE) mem_.readBytes(pb + 28, sp.handshake.data(), 8);
                    } else if (csCode == 11) { // SerSetBrk
                        sp.breakAsserted = true;
                    } else if (csCode == 12) { // SerClrBrk
                        sp.breakAsserted = false;
                    } else if (csCode == 13) { // SerSetBaud(baudRate: 16-bit)
                        uint16_t br = mem_.read16(pb + 28);
                        if (br > 0) sp.baudRate = br;
                    } else if (csCode == 17) { // DTR assert
                        sp.dtrAsserted = true;
                    } else if (csCode == 18) { // DTR negate
                        sp.dtrAsserted = false;
                    }
                } else if (refNum == -10) {
                    // MacTCP .IPP Driver Control calls
                    switch (csCode) {
                        case 15: { // ipctlGetAddr
                            if (pb + 36u <= RAM_SIZE) {
                                mem_.write32(pb + 28, 0x7F000001u); // ourAddress = 127.0.0.1
                                mem_.write32(pb + 32, 0xFF000000u); // ourNetMask = 255.0.0.0
                            }
                            err = 0;
                            break;
                        }
                        case 30: { // TCPCreate
                            uint32_t sp = mem_.newPtr(64, true);
                            if (!sp) {
                                err = -23003; // insufficientResources
                            } else {
                                MacTCPStream st;
                                st.streamPtr = sp;
                                st.state = 0;
                                tcpStreams_[sp] = st;
                                if (pb + 32u <= RAM_SIZE) mem_.write32(pb + 28, sp);
                                err = 0;
                            }
                            break;
                        }
                        case 31:   // TCPPassiveOpen
                        case 32: { // TCPActiveOpen
                            uint32_t sp = (pb + 32u <= RAM_SIZE) ? (mem_.read32(pb + 28) & 0x00FFFFFFu) : 0u;
                            auto it = tcpStreams_.find(sp);
                            if (it == tcpStreams_.end()) {
                                err = -23002; // invalidStreamPtr
                            } else {
                                if (pb + 48u <= RAM_SIZE) {
                                    it->second.remoteHost = mem_.read32(pb + 36);
                                    it->second.remotePort = mem_.read16(pb + 40);
                                    it->second.localPort  = mem_.read16(pb + 46);
                                }
                                it->second.state = (csCode == 31) ? 2 : 0;
                                err = -23015; // openFailed (offline clean error without crashing)
                            }
                            break;
                        }
                        case 34:   // TCPSend
                        case 36: { // TCPRcv
                            uint32_t sp = (pb + 32u <= RAM_SIZE) ? (mem_.read32(pb + 28) & 0x00FFFFFFu) : 0u;
                            if (tcpStreams_.find(sp) == tcpStreams_.end()) {
                                err = -23002; // invalidStreamPtr
                            } else {
                                if (csCode == 36 && pb + 40u <= RAM_SIZE) mem_.write16(pb + 38, 0); // rcvBuffLen = 0
                                err = -23008; // connectionDoesntExist
                            }
                            break;
                        }
                        case 38:   // TCPClose
                        case 39: { // TCPAbort
                            uint32_t sp = (pb + 32u <= RAM_SIZE) ? (mem_.read32(pb + 28) & 0x00FFFFFFu) : 0u;
                            auto it = tcpStreams_.find(sp);
                            if (it == tcpStreams_.end()) {
                                err = -23002;
                            } else {
                                it->second.state = 0;
                                err = 0;
                            }
                            break;
                        }
                        case 40: { // TCPStatus
                            uint32_t sp = (pb + 32u <= RAM_SIZE) ? (mem_.read32(pb + 28) & 0x00FFFFFFu) : 0u;
                            auto it = tcpStreams_.find(sp);
                            if (it == tcpStreams_.end()) {
                                err = -23002;
                            } else {
                                // TCPStatusPB starts at pb + 32 (remoteHost+0, remotePort+4, localHost+6, localPort+10,
                                // tosFlags+12, precedence+13, connectionState+14, sendWindow+16, rcvWindow+18, ...)
                                if (pb + 72u <= RAM_SIZE) {
                                    mem_.zeroBytes(pb + 32, 40);
                                    mem_.write32(pb + 32, it->second.remoteHost);
                                    mem_.write16(pb + 36, it->second.remotePort);
                                    mem_.write32(pb + 38, 0x7F000001u); // localHost = 127.0.0.1
                                    mem_.write16(pb + 42, it->second.localPort);
                                    mem_.write8(pb + 46, it->second.state);
                                    mem_.write16(pb + 48, 4096); // sendWindow
                                    mem_.write16(pb + 50, 4096); // rcvWindow
                                }
                                err = 0;
                            }
                            break;
                        }
                        case 42: { // TCPRelease
                            uint32_t sp = (pb + 32u <= RAM_SIZE) ? (mem_.read32(pb + 28) & 0x00FFFFFFu) : 0u;
                            auto it = tcpStreams_.find(sp);
                            if (it == tcpStreams_.end()) {
                                err = -23002;
                            } else {
                                tcpStreams_.erase(it);
                                mem_.disposePtr(sp);
                                err = 0;
                            }
                            break;
                        }
                        default:
                            err = 0;
                            break;
                    }
                } else if (refNum == -49) {
                    // Video Driver .Display_Video Control calls (csParam at pb + 28 holds param struct Ptr)
                    uint32_t paramPtr = (pb + 32u <= RAM_SIZE) ? (mem_.read32(pb + 28) & 0x00FFFFFFu) : 0u;
                    switch (csCode) {
                        case 0: { // cscReset
                            videoDriverMode_ = 128;
                            colorQD_.setDepth(colorQD_.mainGDevice(), 1, 0, 0);
                            if (paramPtr && paramPtr + 12u <= RAM_SIZE) {
                                mem_.write16(paramPtr + 0, videoDriverMode_);
                                mem_.write16(paramPtr + 6, 0);
                                mem_.write32(paramPtr + 8, mem_.screenBase());
                            }
                            break;
                        }
                        case 2: { // cscSetMode (VDPageInfo*)
                            if (paramPtr && paramPtr + 12u <= RAM_SIZE) {
                                uint16_t mode = mem_.read16(paramPtr + 0);
                                if (mode >= 128 && mode <= 133) {
                                    videoDriverMode_ = mode;
                                    int16_t depth = (mode == 128) ? 1 : (mode == 129 ? 2 : (mode == 130 ? 4 : (mode == 131 ? 8 : (mode == 132 ? 16 : 32))));
                                    colorQD_.setDepth(colorQD_.mainGDevice(), std::min<int16_t>(depth, 8), 0, 0);
                                    mem_.write16(paramPtr + 6, 0);
                                    mem_.write32(paramPtr + 8, mem_.screenBase());
                                } else {
                                    err = -17; // controlErr
                                }
                            }
                            break;
                        }
                        case 3:   // cscSetEntries (VDSetEntryRecord*)
                        case 8: { // cscDirectSetEntries
                            if (paramPtr && paramPtr + 8u <= RAM_SIZE) {
                                uint32_t tbl = mem_.read32(paramPtr + 0) & 0x00FFFFFFu;
                                int16_t start = static_cast<int16_t>(mem_.read16(paramPtr + 4));
                                int16_t count = static_cast<int16_t>(mem_.read16(paramPtr + 6));
                                if (tbl && count >= 0) colorQD_.setEntries(start, count, tbl);
                            }
                            break;
                        }
                        case 4: { // cscSetGamma (VDGammaRecord*)
                            if (paramPtr && paramPtr + 4u <= RAM_SIZE) {
                                videoDriverGammaPtr_ = mem_.read32(paramPtr + 0);
                            }
                            break;
                        }
                        case 5: { // cscGrayPage (VDPageInfo*)
                            PortSurface savedSurf = qd_.targetSurface();
                            qd_.clearTargetSurface();
                            GrafState saved = qd_.state();
                            qd_.resetClip();
                            qd_.setOrigin(0, 0);
                            qd_.fillRect({0, 0, static_cast<int16_t>(qd_.screenHeight()), static_cast<int16_t>(qd_.screenWidth())},
                                         QuickDraw::PAT_GRAY);
                            qd_.state() = saved;
                            qd_.setTargetSurface(savedSurf);
                            mem_.markDisplayDirty();
                            break;
                        }
                        case 6: { // cscSetGray (VDGrayRecord*)
                            if (paramPtr && paramPtr < RAM_SIZE) {
                                videoDriverGray_ = (mem_.read8(paramPtr) != 0);
                            }
                            break;
                        }
                        default:
                            break;
                    }
                } else if (refNum == -12) {
                    // AppleTalk .MPP Driver Control calls (AppleTalk.h csCodes 243..259)
                    auto parseEntity = [&](uint32_t entPtr, std::string& obj, std::string& type, std::string& zone) {
                        entPtr &= 0x00FFFFFFu;
                        if (!entPtr || entPtr >= RAM_SIZE) return;
                        uint32_t p = entPtr;
                        obj = mem_.readPString(p);
                        p += 1u + mem_.read8(p);
                        if (p < RAM_SIZE) {
                            type = mem_.readPString(p);
                            p += 1u + mem_.read8(p);
                        }
                        if (p < RAM_SIZE) zone = mem_.readPString(p);
                    };
                    auto nbpWildMatch = [](const std::string& pat, const std::string& val) -> bool {
                        if (pat.empty() || pat == "=" || pat == "*") return true;
                        if (pat.size() != val.size()) return false;
                        for (size_t i = 0; i < pat.size(); ++i) {
                            if (std::tolower(static_cast<unsigned char>(pat[i])) !=
                                std::tolower(static_cast<unsigned char>(val[i]))) return false;
                        }
                        return true;
                    };
                    switch (csCode) {
                        case 248: { // openSkt (DDP socket open)
                            uint8_t req = mem_.read8(pb + 28);
                            if (req == 0) {
                                uint8_t skt = nextAtalkSkt_++;
                                if (nextAtalkSkt_ < 128) nextAtalkSkt_ = 128;
                                mem_.write8(pb + 28, skt);
                            }
                            err = 0;
                            break;
                        }
                        case 251: { // lookupName (PLookupName)
                            uint32_t entPtr = (pb + 34u <= RAM_SIZE) ? (mem_.read32(pb + 30) & 0x00FFFFFFu) : 0u;
                            uint32_t retBuf = (pb + 38u <= RAM_SIZE) ? (mem_.read32(pb + 34) & 0x00FFFFFFu) : 0u;
                            uint16_t retSz  = (pb + 40u <= RAM_SIZE) ? mem_.read16(pb + 38) : 0u;
                            uint16_t maxGet = (pb + 42u <= RAM_SIZE) ? mem_.read16(pb + 40) : 0u;
                            std::string qObj, qType, qZone;
                            parseEntity(entPtr, qObj, qType, qZone);
                            uint16_t gotten = 0;
                            uint32_t off = 0;
                            for (const auto& entry : nbpNames_) {
                                if (gotten >= maxGet) break;
                                if (!nbpWildMatch(qObj, entry.obj) || !nbpWildMatch(qType, entry.type) ||
                                    !nbpWildMatch(qZone, entry.zone)) continue;
                                uint32_t tupleLen = 5u + (1u + static_cast<uint32_t>(entry.obj.size())) +
                                                    (1u + static_cast<uint32_t>(entry.type.size())) +
                                                    (1u + static_cast<uint32_t>(entry.zone.size()));
                                if (retBuf && off + tupleLen <= retSz && retBuf + off + tupleLen <= RAM_SIZE) {
                                    // Tuple header: AddrBlock (aNet:2=1, aNode:1=42, aSocket:1) + enumerator:1
                                    mem_.write16(retBuf + off + 0, 1u);
                                    mem_.write8(retBuf + off + 2, 42u);
                                    mem_.write8(retBuf + off + 3, entry.socket);
                                    mem_.write8(retBuf + off + 4, static_cast<uint8_t>(gotten + 1));
                                    uint32_t ep = retBuf + off + 5u;
                                    mem_.writePString(ep, entry.obj);  ep += 1u + static_cast<uint32_t>(entry.obj.size());
                                    mem_.writePString(ep, entry.type); ep += 1u + static_cast<uint32_t>(entry.type.size());
                                    mem_.writePString(ep, entry.zone);
                                    off += tupleLen;
                                    gotten++;
                                }
                            }
                            if (pb + 44u <= RAM_SIZE) mem_.write16(pb + 42, gotten);
                            err = 0;
                            break;
                        }
                        case 252: { // removeName (PRemoveName)
                            uint32_t entPtr = (pb + 34u <= RAM_SIZE) ? (mem_.read32(pb + 30) & 0x00FFFFFFu) : 0u;
                            std::string qObj, qType, qZone;
                            parseEntity(entPtr, qObj, qType, qZone);
                            auto oldSz = nbpNames_.size();
                            nbpNames_.erase(std::remove_if(nbpNames_.begin(), nbpNames_.end(),
                                [&](const NBPNameEntry& e) {
                                    return nbpWildMatch(qObj, e.obj) && nbpWildMatch(qType, e.type);
                                }), nbpNames_.end());
                            err = (nbpNames_.size() < oldSz) ? 0 : -1098; // nbpNotFound
                            break;
                        }
                        case 253: { // registerName (PRegisterName: ntQElPtr at +30 -> NamesTableEntry)
                            uint32_t qelPtr = (pb + 34u <= RAM_SIZE) ? (mem_.read32(pb + 30) & 0x00FFFFFFu) : 0u;
                            uint8_t verify  = (pb + 35u <= RAM_SIZE) ? mem_.read8(pb + 34) : 0u;
                            // NamesTableEntry: +0 qLink(4), +4 aNet(2), +6 aNode(1), +7 aSocket(1), +8 enumerator(1), +9 entityData
                            std::string obj, type, zone;
                            uint8_t skt = 128;
                            if (qelPtr && qelPtr + 12u <= RAM_SIZE) {
                                skt = mem_.read8(qelPtr + 7);
                                if (skt == 0) skt = 128;
                                parseEntity(qelPtr + 9u, obj, type, zone);
                            }
                            if (zone.empty()) zone = "*";
                            bool dup = false;
                            if (verify) {
                                for (const auto& e : nbpNames_) {
                                    if (nbpWildMatch(obj, e.obj) && nbpWildMatch(type, e.type)) { dup = true; break; }
                                }
                            }
                            if (dup) {
                                err = -1096; // nbpDuplicate
                            } else {
                                nbpNames_.push_back({qelPtr, obj, type, zone, skt});
                                err = 0;
                            }
                            break;
                        }
                        case 256: { // setSelfSend
                            uint8_t newFlag = mem_.read8(pb + 28);
                            mem_.write8(pb + 29, atalkSelfSend_ ? 1u : 0u);
                            atalkSelfSend_ = (newFlag != 0);
                            err = 0;
                            break;
                        }
                        case 258: { // GetATalkInfo (PGetAppleTalkInfo)
                            if (pb + 70u <= RAM_SIZE) {
                                mem_.write16(pb + 28, 1u);           // version
                                mem_.write32(pb + 30, 0u);           // varsPtr
                                mem_.write32(pb + 34, 0u);           // DCEPtr
                                mem_.write16(pb + 38, 0u);           // portID
                                mem_.write32(pb + 40, 0x00000001u);  // configuration (Phase 2)
                                mem_.write16(pb + 44, atalkSelfSend_ ? 1u : 0u); // selfSend
                                mem_.write16(pb + 46, 1u);           // netLo
                                mem_.write16(pb + 48, 1u);           // netHi
                                mem_.write32(pb + 50, 0x0000012Au);  // ourAdd: net 1, node 42
                                mem_.write32(pb + 54, 0x00000101u);  // routerAddr: net 1, node 1
                                mem_.write16(pb + 58, 8u);           // numOfPHs
                                mem_.write16(pb + 60, 12u);          // numOfSkts
                                mem_.write16(pb + 62, 8u);           // numNBPEs
                                mem_.write32(pb + 64, 0u);           // nTQueue
                                mem_.write16(pb + 68, 6u);           // LAlength
                            }
                            if (pb + 78u <= RAM_SIZE) {
                                uint32_t zPtr = mem_.read32(pb + 74) & 0x00FFFFFFu;
                                if (zPtr && zPtr + 2u <= RAM_SIZE) mem_.writePString(zPtr, "*");
                            }
                            err = 0;
                            break;
                        }
                        default:
                            err = 0;
                            break;
                    }
                } else if (refNum == -11) {
                    // AppleTalk .ATP Driver Control calls
                    if (csCode == 254) { // openATPSkt
                        if (mem_.read8(pb + 28) == 0) {
                            uint8_t skt = nextAtalkSkt_++;
                            if (nextAtalkSkt_ < 128) nextAtalkSkt_ = 128;
                            mem_.write8(pb + 28, skt);
                        }
                        err = 0;
                    } else if (csCode == 255 || csCode == 248) { // sendRequest / nSendRequest
                        err = -1096; // reqFailed (non-blocking clean failure)
                    } else {
                        err = 0;
                    }
                } else if (refNum == -41) {
                    // AppleTalk .XPP Driver Control calls
                    if (csCode == 249 && pb + 36u <= RAM_SIZE) { // getParms
                        mem_.write16(pb + 30, 578u);  // aspMaxCmdSize
                        mem_.write16(pb + 32, 4624u); // aspQuantumSize
                        mem_.write16(pb + 34, 8u);    // numSesss
                        err = 0;
                    } else if (csCode == 255 || csCode == 251) { // openSess / getStatus
                        err = -1066; // aspNoServers (non-blocking clean failure)
                    } else {
                        err = 0;
                    }
                }
                mem_.write16(pb + 16, static_cast<uint16_t>(err)); // ioResult
            }
            cpu_.d[0] = static_cast<uint32_t>(static_cast<int32_t>(err));
            cpu_.setNZ(cpu_.d[0], 2);
            return true;
        }
        case 0xA005: { // Device Manager _Status (Serial -6..-9, MacTCP .IPP -10, .Display_Video -49)
            uint32_t pb = cpu_.a[0] & 0x00FFFFFFu;
            int16_t err = 0;
            if (pb && pb + 28u <= RAM_SIZE) {
                int16_t refNum = static_cast<int16_t>(mem_.read16(pb + 24));
                uint16_t csCode = mem_.read16(pb + 26);
                if (refNum <= -6 && refNum >= -9) {
                    if (csCode == 2) { // SerGetBuf -> 0 pending input bytes
                        if (pb + 32u <= RAM_SIZE) mem_.write32(pb + 28, 0u);
                    } else if (csCode == 8) { // SerStatus -> 6-byte SerStaRec (idle, no errors)
                        if (pb + 34u <= RAM_SIZE) mem_.zeroBytes(pb + 28, 6);
                    }
                } else if (refNum == -10) {
                    if (csCode == 15 && pb + 36u <= RAM_SIZE) { // ipctlGetAddr via Status
                        mem_.write32(pb + 28, 0x7F000001u);
                        mem_.write32(pb + 32, 0xFF000000u);
                    }
                } else if (refNum == -12) {
                    // AppleTalk .MPP Status calls (GetNodeAddress csCode=1 / GetATalkInfo csCode=258)
                    if (csCode == 1 && pb + 32u <= RAM_SIZE) {
                        mem_.write16(pb + 28, 42u); // myNode = 42
                        mem_.write16(pb + 30, 1u);  // myNet  = 1
                    } else if (csCode == 258 && pb + 54u <= RAM_SIZE) {
                        mem_.write16(pb + 28, 1u);
                        mem_.write16(pb + 46, 1u);
                        mem_.write16(pb + 48, 1u);
                        mem_.write32(pb + 50, 0x0000012Au); // net 1, node 42
                    }
                } else if (refNum == -49) {
                    // Video Driver .Display_Video Status calls
                    uint32_t paramPtr = (pb + 32u <= RAM_SIZE) ? (mem_.read32(pb + 28) & 0x00FFFFFFu) : 0u;
                    switch (csCode) {
                        case 2: { // cscGetMode (VDPageInfo*)
                            if (paramPtr && paramPtr + 12u <= RAM_SIZE) {
                                mem_.write16(paramPtr + 0, videoDriverMode_);
                                mem_.write32(paramPtr + 2, 0u);
                                mem_.write16(paramPtr + 6, 0u);
                                mem_.write32(paramPtr + 8, mem_.screenBase());
                            }
                            break;
                        }
                        case 3: { // cscGetEntries (VDSetEntryRecord*)
                            if (paramPtr && paramPtr + 8u <= RAM_SIZE) {
                                uint32_t tbl = mem_.read32(paramPtr + 0) & 0x00FFFFFFu;
                                int16_t start = static_cast<int16_t>(mem_.read16(paramPtr + 4));
                                int16_t count = static_cast<int16_t>(mem_.read16(paramPtr + 6));
                                if (tbl && count >= 0) {
                                    int n = std::min<int>(count + 1, 256);
                                    for (int i = 0; i < n; ++i) {
                                        uint32_t ep = tbl + static_cast<uint32_t>(i) * 8u;
                                        if (ep + 8u > RAM_SIZE) break;
                                        uint32_t idx = (start >= 0)
                                            ? static_cast<uint32_t>((start + i) & 0xFF)
                                            : static_cast<uint32_t>(mem_.read16(ep) & 0xFFu);
                                        MacRGB16 rgb = colorQD_.index2Color(idx);
                                        if (start >= 0) mem_.write16(ep + 0, static_cast<uint16_t>(idx));
                                        mem_.write16(ep + 2, rgb.r);
                                        mem_.write16(ep + 4, rgb.g);
                                        mem_.write16(ep + 6, rgb.b);
                                    }
                                }
                            }
                            break;
                        }
                        case 4: { // cscGetPageCnt (VDPageInfo*)
                            if (paramPtr && paramPtr + 8u <= RAM_SIZE) {
                                mem_.write16(paramPtr + 6, 1u); // csPage = 1 page
                            }
                            break;
                        }
                        case 5: { // cscGetBaseAddr (VDPageInfo*)
                            if (paramPtr && paramPtr + 12u <= RAM_SIZE) {
                                mem_.write32(paramPtr + 8, mem_.screenBase());
                            }
                            break;
                        }
                        case 6: { // cscGetGray (VDGrayRecord*)
                            if (paramPtr && paramPtr < RAM_SIZE) {
                                mem_.write8(paramPtr, videoDriverGray_ ? 1u : 0u);
                            }
                            break;
                        }
                        case 8: { // cscGetGamma (VDGammaRecord*)
                            if (paramPtr && paramPtr + 4u <= RAM_SIZE) {
                                mem_.write32(paramPtr + 0, videoDriverGammaPtr_);
                            }
                            break;
                        }
                        default:
                            break;
                    }
                }
                mem_.write16(pb + 16, static_cast<uint16_t>(err)); // ioResult
            }
            cpu_.d[0] = static_cast<uint32_t>(static_cast<int32_t>(err));
            cpu_.setNZ(cpu_.d[0], 2);
            return true;
        }
        case 0xA051: // _ReadXPRam
        case 0xA052: // _WriteXPRam
            cpu_.d[0] = 0;
            return true;
        case 0xA06E: // _SlotManager
            return handleSlotManager();
        case 0xA08B: // _CommToolboxDispatch
            return handleCommToolboxDispatch();
        case 0xA028: { // _RecoverHandle(A0=ptr) -> A0=handle
            uint32_t ptr = cpu_.a[0] & 0x00FFFFFFu;
            uint32_t found = 0;
            for (uint32_t i = 0; i < MASTER_PTR_COUNT; ++i) {
                uint32_t mp = MASTER_PTR_BASE + i * 4u;
                if ((mem_.read32(mp) & 0x00FFFFFFu) == ptr && ptr != 0) { found = mp; break; }
            }
            cpu_.a[0] = found;
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA062: { // _PurgeSpace -> D0=total, A0=contig
            uint32_t fm = mem_.freeMem();
            cpu_.d[0] = fm;
            cpu_.a[0] = mem_.maxBlock();
            return true;
        }
    }
    return false;
}

bool Toolbox::handleQuickDrawTrap(uint16_t op) {
    switch (op) {
        case 0xA86E: { // _InitGraf(globalPtr)
            qdGlobalsPtr_ = cpu_.pop32();
            // Store pointer to QuickDraw globals at 0(A5) as required by MPW/THINK C/Pascal!
            mem_.write32(cpu_.a[5], qdGlobalsPtr_);
            // Fill standard QuickDraw globals below globalPtr (thePort at 0, white -8, black -16, gray -24, ltGray -32, dkGray -40, screenBits -122)
            mem_.write32(qdGlobalsPtr_, screenPort_);
            mem_.writeBytes(qdGlobalsPtr_ - 8,  QuickDraw::PAT_WHITE.data(), 8);
            mem_.writeBytes(qdGlobalsPtr_ - 16, QuickDraw::PAT_BLACK.data(), 8);
            mem_.writeBytes(qdGlobalsPtr_ - 24, QuickDraw::PAT_GRAY.data(), 8);
            mem_.writeBytes(qdGlobalsPtr_ - 32, QuickDraw::PAT_LTGRAY.data(), 8);
            mem_.writeBytes(qdGlobalsPtr_ - 40, QuickDraw::PAT_DKGRAY.data(), 8);
            // screenBits at -122: baseAddr(4), rowBytes(2), bounds(8)
            int16_t scrW = static_cast<int16_t>(mem_.screenWidth());
            int16_t scrH = static_cast<int16_t>(mem_.screenHeight());
            mem_.write32(qdGlobalsPtr_ - 122, mem_.screenBase());
            mem_.write16(qdGlobalsPtr_ - 118, static_cast<uint16_t>(mem_.screenRowBytes()));
            mem_.writeRect(qdGlobalsPtr_ - 116, {0, 0, scrH, scrW});
            // randSeed at -126
            mem_.write32(qdGlobalsPtr_ - 126, 1);
            currentPort_ = screenPort_;
            syncQuickDrawFromPort(currentPort_);
            return true;
        }
        case 0xA86F: // _OpenPort(port)
        case 0xA86D: { // _InitPort(port)
            uint32_t port = cpu_.pop32();
            int16_t scrW = static_cast<int16_t>(mem_.screenWidth());
            int16_t scrH = static_cast<int16_t>(mem_.screenHeight());
            initGrafPortStruct(port, {0, 0, scrH, scrW}, {0, 0, scrH, scrW});
            currentPort_ = port;
            if (qdGlobalsPtr_) mem_.write32(qdGlobalsPtr_, currentPort_);
            syncQuickDrawFromPort(currentPort_);
            return true;
        }
        case 0xA87D: { // _ClosePort(port)
            cpu_.pop32();
            return true;
        }
        case 0xA873: { // _SetPort(port)
            uint32_t port = cpu_.pop32();
            if (port) {
                currentPort_ = port;
                if (qdGlobalsPtr_) mem_.write32(qdGlobalsPtr_, currentPort_);
                syncQuickDrawFromPort(currentPort_);
            }
            return true;
        }
        case 0xA874: { // _GetPort(VAR port)
            uint32_t varPtr = cpu_.pop32();
            if (varPtr) mem_.write32(varPtr, currentPort_);
            return true;
        }
        case 0xA87B: { // _ClipRect(r)
            uint32_t rPtr = cpu_.pop32();
            if (currentPort_ && rPtr) {
                MacRect r = mem_.readRect(rPtr);
                uint32_t h = mem_.read32(currentPort_ + 28);
                if (!h) { h = createRectRegion(r); mem_.write32(currentPort_ + 28, h); }
                else setRegionRect(h, r);
                syncQuickDrawFromPort(currentPort_);
            }
            return true;
        }
        case 0xA879: { // _SetClip(rgn)
            uint32_t rgn = cpu_.pop32();
            if (currentPort_ && rgn) {
                uint32_t h = mem_.read32(currentPort_ + 28);
                setRegionRect(h, regionToRect(rgn));
                syncQuickDrawFromPort(currentPort_);
            }
            return true;
        }
        case 0xA87A: { // _GetClip(rgn)
            uint32_t rgn = cpu_.pop32();
            if (currentPort_ && rgn) {
                uint32_t h = mem_.read32(currentPort_ + 28);
                setRegionRect(rgn, regionToRect(h));
            }
            return true;
        }
        case 0xA87C: { // _BackPat(patPtr)
            uint32_t p = cpu_.pop32();
            if (p && currentPort_) {
                Pattern pat{};
                mem_.readBytes(p, pat.data(), 8);
                qd_.state().backPat = pat;
                colorQD_.setPortBackPat(currentPort_, pat);
            }
            return true;
        }
        case 0xA893: { // _MoveTo(h, v) — fast path avoiding 105-byte double sync
            int16_t v = static_cast<int16_t>(cpu_.pop16());
            int16_t h = static_cast<int16_t>(cpu_.pop16());
            qd_.moveTo(h, v);
            if (currentPort_) mem_.writePoint(currentPort_ + 48, {v, h});
            return true;
        }
        case 0xA880: { // _SetPt(VAR pt, h, v)
            int16_t v = static_cast<int16_t>(cpu_.pop16());
            int16_t h = static_cast<int16_t>(cpu_.pop16());
            uint32_t ptPtr = cpu_.pop32();
            if (ptPtr) mem_.writePoint(ptPtr, {v, h});
            return true;
        }
        case 0xA87E: { // _AddPt(srcPt, VAR dstPt)
            uint32_t dstPtr = cpu_.pop32();
            uint32_t srcVal = cpu_.pop32();
            if (dstPtr) {
                MacPoint d = mem_.readPoint(dstPtr);
                d.v = static_cast<int16_t>(d.v + static_cast<int16_t>((srcVal >> 16) & 0xFFFF));
                d.h = static_cast<int16_t>(d.h + static_cast<int16_t>(srcVal & 0xFFFF));
                mem_.writePoint(dstPtr, d);
            }
            return true;
        }
        case 0xA87F: { // _SubPt(srcPt, VAR dstPt)
            uint32_t dstPtr = cpu_.pop32();
            uint32_t srcVal = cpu_.pop32();
            if (dstPtr) {
                MacPoint d = mem_.readPoint(dstPtr);
                d.v = static_cast<int16_t>(d.v - static_cast<int16_t>((srcVal >> 16) & 0xFFFF));
                d.h = static_cast<int16_t>(d.h - static_cast<int16_t>(srcVal & 0xFFFF));
                mem_.writePoint(dstPtr, d);
            }
            return true;
        }
        case 0xA865: { // _GetPixel(h, v) -> Boolean
            int16_t v = static_cast<int16_t>(cpu_.pop16());
            int16_t h = static_cast<int16_t>(cpu_.pop16());
            syncQuickDrawFromPort(currentPort_);
            bool set = false;
            if (currentPort_) {
                bool isC = (mem_.read16(currentPort_ + 6) & 0xC000u) == 0xC000u;
                uint32_t base = 0;
                uint16_t rb = 0;
                MacRect bounds{};
                int depth = 1;
                if (isC) {
                    uint32_t pm = mem_.derefHandle(mem_.read32(currentPort_ + 2));
                    if (pm) {
                        base = mem_.read32(pm + 0) & 0x00FFFFFFu;
                        rb = mem_.read16(pm + 4) & 0x3FFFu;
                        bounds = mem_.readRect(pm + 6);
                        depth = std::max<int>(1, mem_.read16(pm + 32));
                    }
                } else {
                    base = mem_.read32(currentPort_ + 2) & 0x00FFFFFFu;
                    rb = mem_.read16(currentPort_ + 6) & 0x3FFFu;
                    bounds = mem_.readRect(currentPort_ + 8);
                }
                int lx = static_cast<int>(h) - bounds.left;
                int ly = static_cast<int>(v) - bounds.top;
                if (base && rb && lx >= 0 && ly >= 0 && lx < bounds.width() && ly < bounds.height()) {
                    if (depth == 1) {
                        uint8_t b = mem_.read8(base + static_cast<uint32_t>(ly * rb + (lx >> 3)));
                        set = ((b & (0x80u >> (lx & 7))) != 0);
                    } else if (depth == 8) {
                        set = (mem_.read8(base + static_cast<uint32_t>(ly * rb + lx)) != 0);
                    }
                }
            }
            mem_.write16(cpu_.a[7], set ? 0x0100 : 0x0000);
            return true;
        }
        case 0xA836: { // _GetMaskTable -> A0 = Ptr to 32-byte bit mask table
            if (!maskTableAddr_) {
                maskTableAddr_ = mem_.newPtr(32, true);
                if (maskTableAddr_) {
                    for (int i = 0; i < 16; ++i) {
                        uint16_t m = static_cast<uint16_t>(0xFFFFu >> i);
                        mem_.write16(maskTableAddr_ + static_cast<uint32_t>(i * 2), m);
                    }
                }
            }
            cpu_.a[0] = maskTableAddr_;
            return true;
        }
        case 0xA838: { // _CalcMask(srcPtr, dstPtr, srcRow, dstRow, height, words)
            int16_t words  = static_cast<int16_t>(cpu_.pop16());
            int16_t height = static_cast<int16_t>(cpu_.pop16());
            int16_t dstRow = static_cast<int16_t>(cpu_.pop16());
            int16_t srcRow = static_cast<int16_t>(cpu_.pop16());
            uint32_t dstP  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t srcP  = cpu_.pop32() & 0x00FFFFFFu;
            if (srcP && dstP && words > 0 && height > 0) {
                int w = words * 16;
                std::vector<uint8_t> srcBit(static_cast<size_t>(w * height), 0);
                std::vector<uint8_t> ext(static_cast<size_t>(w * height), 0);
                for (int y = 0; y < height; ++y) {
                    for (int x = 0; x < w; ++x) {
                        uint8_t b = mem_.read8(srcP + static_cast<uint32_t>(y * srcRow + (x >> 3)));
                        if (b & (0x80u >> (x & 7))) srcBit[static_cast<size_t>(y * w + x)] = 1;
                    }
                }
                std::deque<std::pair<int, int>> q;
                auto trySeed = [&](int x, int y) {
                    size_t idx = static_cast<size_t>(y * w + x);
                    if (!srcBit[idx] && !ext[idx]) { ext[idx] = 1; q.emplace_back(x, y); }
                };
                for (int x = 0; x < w; ++x) { trySeed(x, 0); trySeed(x, height - 1); }
                for (int y = 0; y < height; ++y) { trySeed(0, y); trySeed(w - 1, y); }
                while (!q.empty()) {
                    auto [cx, cy] = q.front(); q.pop_front();
                    if (cx > 0) trySeed(cx - 1, cy);
                    if (cx + 1 < w) trySeed(cx + 1, cy);
                    if (cy > 0) trySeed(cx, cy - 1);
                    if (cy + 1 < height) trySeed(cx, cy + 1);
                }
                for (int y = 0; y < height; ++y) {
                    for (int bx = 0; bx < words * 2; ++bx) {
                        uint8_t out = 0;
                        for (int bit = 0; bit < 8; ++bit) {
                            if (!ext[static_cast<size_t>(y * w + bx * 8 + bit)]) out |= static_cast<uint8_t>(0x80u >> bit);
                        }
                        mem_.write8(dstP + static_cast<uint32_t>(y * dstRow + bx), out);
                    }
                }
            }
            return true;
        }
        case 0xA8CF: { // _PackBits(VAR srcPtr, VAR dstPtr, srcBytes)
            int16_t srcBytes = static_cast<int16_t>(cpu_.pop16());
            uint32_t dstPP   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t srcPP   = cpu_.pop32() & 0x00FFFFFFu;
            if (srcPP && dstPP && srcBytes > 0) {
                uint32_t sp = mem_.read32(srcPP) & 0x00FFFFFFu;
                uint32_t dp = mem_.read32(dstPP) & 0x00FFFFFFu;
                int i = 0;
                while (i < srcBytes) {
                    uint8_t b = mem_.read8(sp + static_cast<uint32_t>(i));
                    int run = 1;
                    while (i + run < srcBytes && run < 128 && mem_.read8(sp + static_cast<uint32_t>(i + run)) == b) run++;
                    if (run >= 3) {
                        mem_.write8(dp++, static_cast<uint8_t>(257 - run));
                        mem_.write8(dp++, b);
                        i += run;
                    } else {
                        int litStart = i;
                        int litLen = 0;
                        while (i < srcBytes && litLen < 128) {
                            uint8_t c = mem_.read8(sp + static_cast<uint32_t>(i));
                            int r = 1;
                            while (i + r < srcBytes && r < 3 && mem_.read8(sp + static_cast<uint32_t>(i + r)) == c) r++;
                            if (r >= 3) break;
                            i++; litLen++;
                        }
                        mem_.write8(dp++, static_cast<uint8_t>(litLen - 1));
                        for (int k = 0; k < litLen; ++k) mem_.write8(dp++, mem_.read8(sp + static_cast<uint32_t>(litStart + k)));
                    }
                }
                mem_.write32(srcPP, sp + static_cast<uint32_t>(srcBytes));
                mem_.write32(dstPP, dp);
            }
            return true;
        }
        case 0xA8D0: { // _UnpackBits(VAR srcPtr, VAR dstPtr, dstBytes)
            int16_t dstBytes = static_cast<int16_t>(cpu_.pop16());
            uint32_t dstPP   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t srcPP   = cpu_.pop32() & 0x00FFFFFFu;
            if (srcPP && dstPP && dstBytes > 0) {
                uint32_t sp = mem_.read32(srcPP) & 0x00FFFFFFu;
                uint32_t dp = mem_.read32(dstPP) & 0x00FFFFFFu;
                int written = 0;
                while (written < dstBytes) {
                    int8_t hdr = static_cast<int8_t>(mem_.read8(sp++));
                    if (hdr >= 0) {
                        int n = static_cast<int>(hdr) + 1;
                        for (int k = 0; k < n && written < dstBytes; ++k, ++written) mem_.write8(dp++, mem_.read8(sp++));
                    } else if (hdr != -128) {
                        int n = 1 - static_cast<int>(hdr);
                        uint8_t val = mem_.read8(sp++);
                        for (int k = 0; k < n && written < dstBytes; ++k, ++written) mem_.write8(dp++, val);
                    }
                }
                mem_.write32(srcPP, sp);
                mem_.write32(dstPP, dp);
            }
            return true;
        }
        case 0xA881: { // _EqualPt(pt1, pt2) -> Boolean
            uint32_t p2 = cpu_.pop32();
            uint32_t p1 = cpu_.pop32();
            mem_.write16(cpu_.a[7], (p1 == p2) ? 0x0100 : 0x0000);
            return true;
        }
        case 0xA866: { // _StuffHex(thingPtr, s)
            uint32_t sPtr = cpu_.pop32();
            uint32_t dstPtr = cpu_.pop32();
            if (sPtr && dstPtr) {
                std::string hex = mem_.readPString(sPtr);
                auto hexVal = [](char c) -> int {
                    if (c >= '0' && c <= '9') return c - '0';
                    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                    return 0;
                };
                for (size_t i = 0; i + 1 < hex.size(); i += 2) {
                    uint8_t b = static_cast<uint8_t>((hexVal(hex[i]) << 4) | hexVal(hex[i + 1]));
                    mem_.write8(dstPtr + static_cast<uint32_t>(i / 2), b);
                }
            }
            return true;
        }
        case 0xA894: { // _Move(dh, dv)
            int16_t dv = static_cast<int16_t>(cpu_.pop16());
            int16_t dh = static_cast<int16_t>(cpu_.pop16());
            syncQuickDrawFromPort(currentPort_);
            qd_.move(dh, dv);
            syncPortFromQuickDraw(currentPort_);
            return true;
        }
        case 0xA891: { // _LineTo(h, v)
            int16_t v = static_cast<int16_t>(cpu_.pop16());
            int16_t h = static_cast<int16_t>(cpu_.pop16());
            syncQuickDrawFromPort(currentPort_);
            qd_.lineTo(h, v);
            syncPortFromQuickDraw(currentPort_);
            return true;
        }
        case 0xA892: { // _Line(dh, dv)
            int16_t dv = static_cast<int16_t>(cpu_.pop16());
            int16_t dh = static_cast<int16_t>(cpu_.pop16());
            syncQuickDrawFromPort(currentPort_);
            qd_.line(dh, dv);
            syncPortFromQuickDraw(currentPort_);
            return true;
        }
        case 0xA89B: { // _PenSize(w, h)
            int16_t h = static_cast<int16_t>(cpu_.pop16());
            int16_t w = static_cast<int16_t>(cpu_.pop16());
            qd_.state().penW = std::max<int16_t>(1, w);
            qd_.state().penH = std::max<int16_t>(1, h);
            syncPortFromQuickDraw(currentPort_);
            return true;
        }
        case 0xA89C: { // _PenMode(mode)
            qd_.state().penMode = static_cast<int16_t>(cpu_.pop16());
            syncPortFromQuickDraw(currentPort_);
            return true;
        }
        case 0xA89D: { // _PenPat(patPtr)
            uint32_t p = cpu_.pop32();
            if (p) {
                Pattern pat{};
                mem_.readBytes(p, pat.data(), 8);
                qd_.state().penPat = pat;
                if (currentPort_) colorQD_.setPortPenPat(currentPort_, pat);
            }
            return true;
        }
        case 0xA89E: { // _PenNormal()
            qd_.penNormal();
            syncPortFromQuickDraw(currentPort_);
            return true;
        }
        case 0xA896: qd_.state().pnVis--; syncPortFromQuickDraw(currentPort_); return true; // _HidePen
        case 0xA897: qd_.state().pnVis++; syncPortFromQuickDraw(currentPort_); return true; // _ShowPen
        case 0xA89A: { // _GetPen(VAR pt)
            uint32_t ptPtr = cpu_.pop32();
            syncQuickDrawFromPort(currentPort_);
            if (ptPtr) mem_.writePoint(ptPtr, qd_.state().penLoc);
            return true;
        }
        case 0xA887: qd_.state().txFont = static_cast<int16_t>(cpu_.pop16()); syncPortFromQuickDraw(currentPort_); return true;
        case 0xA888: qd_.state().txFace = static_cast<uint8_t>(cpu_.pop16() & 0xFF); syncPortFromQuickDraw(currentPort_); return true;
        case 0xA889: qd_.state().txMode = static_cast<int16_t>(cpu_.pop16()); syncPortFromQuickDraw(currentPort_); return true;
        case 0xA88A: qd_.state().txSize = static_cast<int16_t>(cpu_.pop16()); syncPortFromQuickDraw(currentPort_); return true;
        case 0xA883: { // _DrawChar(ch)
            uint8_t ch = static_cast<uint8_t>(cpu_.pop16() & 0xFF);
            syncQuickDrawFromPort(currentPort_);
            qd_.drawChar(ch);
            syncPortFromQuickDraw(currentPort_);
            return true;
        }
        case 0xA884: { // _DrawString(s)
            uint32_t p = cpu_.pop32();
            syncQuickDrawFromPort(currentPort_);
            qd_.drawString(mem_.readPString(p));
            syncPortFromQuickDraw(currentPort_);
            return true;
        }
        case 0xA885: { // _DrawText(textBuf, firstByte, byteCount)
            int16_t count = static_cast<int16_t>(cpu_.pop16());
            int16_t first = static_cast<int16_t>(cpu_.pop16());
            uint32_t buf  = cpu_.pop32();
            syncQuickDrawFromPort(currentPort_);
            for (int i = 0; i < count; ++i) {
                qd_.drawChar(mem_.read8(buf + first + i));
            }
            syncPortFromQuickDraw(currentPort_);
            return true;
        }
        case 0xA88C: { // _StringWidth(s) -> int16
            uint32_t p = cpu_.pop32();
            syncQuickDrawFromPort(currentPort_);
            std::string s = p ? mem_.readPString(p) : "";
            int w = measureTextWidth(qd_.state().txFont, qd_.state().txSize, qd_.state().txFace,
                                     reinterpret_cast<const uint8_t*>(s.data()), s.size());
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(w));
            return true;
        }
        case 0xA88D: { // _CharWidth(ch) -> int16
            uint8_t ch = static_cast<uint8_t>(cpu_.pop16() & 0xFF);
            syncQuickDrawFromPort(currentPort_);
            int w = measureCharWidth(qd_.state().txFont, qd_.state().txSize, qd_.state().txFace, ch);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(w));
            return true;
        }
        case 0xA88B: { // _GetFontInfo(VAR info)
            uint32_t p = cpu_.pop32();
            syncQuickDrawFromPort(currentPort_);
            if (p) {
                int16_t asc = 0, desc = 0, widMax = 0, lead = 0;
                computeFontInfo(qd_.state().txFont, qd_.state().txSize, qd_.state().txFace,
                                asc, desc, widMax, lead);
                mem_.write16(p + 0, static_cast<uint16_t>(asc));
                mem_.write16(p + 2, static_cast<uint16_t>(desc));
                mem_.write16(p + 4, static_cast<uint16_t>(widMax));
                mem_.write16(p + 6, static_cast<uint16_t>(lead));
            }
            return true;
        }
        case 0xA837: { // _MeasureText(count: int16, textAddr: Ptr, charLocs: Ptr)
            uint32_t locsPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t textPtr = cpu_.pop32() & 0x00FFFFFFu;
            int16_t  count   = static_cast<int16_t>(cpu_.pop16());
            syncQuickDrawFromPort(currentPort_);
            if (locsPtr && count >= 0) {
                int32_t cur = 0;
                mem_.write16(locsPtr, 0);
                for (int16_t i = 0; i < count; ++i) {
                    uint8_t ch = textPtr ? mem_.read8(textPtr + static_cast<uint32_t>(i)) : 0;
                    cur += measureCharWidth(qd_.state().txFont, qd_.state().txSize, qd_.state().txFace, ch);
                    mem_.write16(locsPtr + static_cast<uint32_t>((i + 1) * 2),
                                 static_cast<uint16_t>(std::min<int32_t>(cur, 32767)));
                }
            }
            return true;
        }
        // Rect geometry utilities
        case 0xA8A7: { // _SetRect(VAR r, left, top, right, bottom)
            int16_t bottom = static_cast<int16_t>(cpu_.pop16());
            int16_t right  = static_cast<int16_t>(cpu_.pop16());
            int16_t top    = static_cast<int16_t>(cpu_.pop16());
            int16_t left   = static_cast<int16_t>(cpu_.pop16());
            uint32_t rPtr  = cpu_.pop32();
            if (rPtr) mem_.writeRect(rPtr, {top, left, bottom, right});
            return true;
        }
        case 0xA8A8: { // _OffsetRect(VAR r, dh, dv)
            int16_t dv = static_cast<int16_t>(cpu_.pop16());
            int16_t dh = static_cast<int16_t>(cpu_.pop16());
            uint32_t rPtr = cpu_.pop32();
            if (rPtr) {
                MacRect r = mem_.readRect(rPtr);
                r.left += dh; r.right += dh; r.top += dv; r.bottom += dv;
                mem_.writeRect(rPtr, r);
            }
            return true;
        }
        case 0xA8A9: { // _InsetRect(VAR r, dh, dv)
            int16_t dv = static_cast<int16_t>(cpu_.pop16());
            int16_t dh = static_cast<int16_t>(cpu_.pop16());
            uint32_t rPtr = cpu_.pop32();
            if (rPtr) {
                MacRect r = mem_.readRect(rPtr);
                r.left += dh; r.right -= dh; r.top += dv; r.bottom -= dv;
                mem_.writeRect(rPtr, r);
            }
            return true;
        }
        case 0xA8AC: { // _Pt2Rect(pt1, pt2, VAR dstRect)
            uint32_t rPtr = cpu_.pop32();
            uint32_t p2   = cpu_.pop32();
            uint32_t p1   = cpu_.pop32();
            int16_t v1 = static_cast<int16_t>((p1 >> 16) & 0xFFFF), h1 = static_cast<int16_t>(p1 & 0xFFFF);
            int16_t v2 = static_cast<int16_t>((p2 >> 16) & 0xFFFF), h2 = static_cast<int16_t>(p2 & 0xFFFF);
            if (rPtr) mem_.writeRect(rPtr, {std::min(v1, v2), std::min(h1, h2), std::max(v1, v2), std::max(h1, h2)});
            return true;
        }
        case 0xA8AD: { // _PtInRect(pt, r) -> Boolean (top byte of word!)
            uint32_t rPtr = cpu_.pop32();
            uint32_t ptVal = cpu_.pop32();
            int16_t v = static_cast<int16_t>((ptVal >> 16) & 0xFFFF);
            int16_t h = static_cast<int16_t>(ptVal & 0xFFFF);
            MacRect r = mem_.readRect(rPtr);
            bool inside = r.contains(h, v);
            mem_.write16(cpu_.a[7], inside ? 0x0100 : 0x0000);
            return true;
        }
        case 0xA8AE: { // _EmptyRect(r) -> Boolean
            uint32_t rPtr = cpu_.pop32();
            bool emp = mem_.readRect(rPtr).empty();
            mem_.write16(cpu_.a[7], emp ? 0x0100 : 0x0000);
            return true;
        }
        // Rect drawing
        case 0xA8A1: { uint32_t r = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.frameRect(mem_.readRect(r)); return true; }
        case 0xA8A2: { uint32_t r = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.paintRect(mem_.readRect(r)); return true; }
        case 0xA8A3: { uint32_t r = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.eraseRect(mem_.readRect(r)); return true; }
        case 0xA8A4: { uint32_t r = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.invertRect(mem_.readRect(r)); return true; }
        case 0xA8A5: { // _FillRect(r, pat)
            uint32_t patPtr = cpu_.pop32();
            uint32_t rPtr   = cpu_.pop32();
            Pattern pat{};
            mem_.readBytes(patPtr, pat.data(), 8);
            syncQuickDrawFromPort(currentPort_);
            qd_.fillRect(mem_.readRect(rPtr), pat);
            return true;
        }
        // RoundRect drawing
        case 0xA8B0: { int16_t oh = cpu_.pop16(), ow = cpu_.pop16(); uint32_t r = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.frameRoundRect(mem_.readRect(r), ow, oh); return true; }
        case 0xA8B1: { int16_t oh = cpu_.pop16(), ow = cpu_.pop16(); uint32_t r = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.paintRoundRect(mem_.readRect(r), ow, oh); return true; }
        case 0xA8B2: { int16_t oh = cpu_.pop16(), ow = cpu_.pop16(); uint32_t r = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.eraseRoundRect(mem_.readRect(r), ow, oh); return true; }
        case 0xA8B3: { int16_t oh = cpu_.pop16(), ow = cpu_.pop16(); uint32_t r = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.invertRoundRect(mem_.readRect(r), ow, oh); return true; }
        case 0xA8B4: {
            uint32_t patPtr = cpu_.pop32();
            int16_t oh = cpu_.pop16(), ow = cpu_.pop16();
            uint32_t rPtr = cpu_.pop32();
            Pattern pat{}; mem_.readBytes(patPtr, pat.data(), 8);
            syncQuickDrawFromPort(currentPort_);
            qd_.fillRoundRect(mem_.readRect(rPtr), ow, oh, pat);
            return true;
        }
        // Oval drawing
        case 0xA8B7: { uint32_t r = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.frameOval(mem_.readRect(r)); return true; }
        case 0xA8B8: { uint32_t r = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.paintOval(mem_.readRect(r)); return true; }
        case 0xA8B9: { uint32_t r = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.eraseOval(mem_.readRect(r)); return true; }
        case 0xA8BA: { uint32_t r = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.invertOval(mem_.readRect(r)); return true; }
        case 0xA8BB: {
            uint32_t patPtr = cpu_.pop32();
            uint32_t rPtr   = cpu_.pop32();
            Pattern pat{}; mem_.readBytes(patPtr, pat.data(), 8);
            syncQuickDrawFromPort(currentPort_);
            qd_.fillOval(mem_.readRect(rPtr), pat);
            return true;
        }
        // Regions
        case 0xA8D8: { // _NewRgn() -> RgnHandle
            uint32_t h = createRectRegion({0, 0, 0, 0});
            mem_.write32(cpu_.a[7], h);
            return true;
        }
        case 0xA8D9: { mem_.disposeHandle(cpu_.pop32()); return true; } // _DisposRgn
        case 0xA8DD: { setRegionRect(cpu_.pop32(), {0,0,0,0}); return true; } // _SetEmptyRgn
        case 0xA8DE: { // _SetRectRgn(rgn, l, t, r, b)
            int16_t b = cpu_.pop16(), r = cpu_.pop16(), t = cpu_.pop16(), l = cpu_.pop16();
            uint32_t h = cpu_.pop32();
            setRegionRect(h, {t, l, b, r});
            return true;
        }
        case 0xA8DF: { // _RectRgn(rgn, r)
            uint32_t rPtr = cpu_.pop32();
            uint32_t h    = cpu_.pop32();
            setRegionRect(h, mem_.readRect(rPtr));
            return true;
        }
        case 0xA8DC: { // _CopyRgn(src, dst)
            uint32_t dst = cpu_.pop32();
            uint32_t src = cpu_.pop32();
            setRegionRect(dst, regionToRect(src));
            return true;
        }
        // Arc drawing (0xA8BE..0xA8C2)
        case 0xA8BE: { int16_t arc = cpu_.pop16(), start = cpu_.pop16(); uint32_t r = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.frameArc(mem_.readRect(r), start, arc); return true; }
        case 0xA8BF: { int16_t arc = cpu_.pop16(), start = cpu_.pop16(); uint32_t r = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.paintArc(mem_.readRect(r), start, arc); return true; }
        case 0xA8C0: { int16_t arc = cpu_.pop16(), start = cpu_.pop16(); uint32_t r = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.eraseArc(mem_.readRect(r), start, arc); return true; }
        case 0xA8C1: { int16_t arc = cpu_.pop16(), start = cpu_.pop16(); uint32_t r = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.invertArc(mem_.readRect(r), start, arc); return true; }
        case 0xA8C2: {
            uint32_t patPtr = cpu_.pop32();
            int16_t arc = cpu_.pop16(), start = cpu_.pop16();
            uint32_t rPtr = cpu_.pop32();
            Pattern pat{}; if (patPtr) mem_.readBytes(patPtr, pat.data(), 8);
            syncQuickDrawFromPort(currentPort_);
            qd_.fillArc(mem_.readRect(rPtr), start, arc, pat);
            return true;
        }
        // Polygon drawing (0xA8C6..0xA8CE)
        case 0xA8C6: { uint32_t poly = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.framePoly(poly); return true; }
        case 0xA8C7: { uint32_t poly = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.paintPoly(poly); return true; }
        case 0xA8C8: { uint32_t poly = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.erasePoly(poly); return true; }
        case 0xA8C9: { uint32_t poly = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.invertPoly(poly); return true; }
        case 0xA8CA: {
            uint32_t patPtr = cpu_.pop32();
            uint32_t poly = cpu_.pop32();
            Pattern pat{}; if (patPtr) mem_.readBytes(patPtr, pat.data(), 8);
            syncQuickDrawFromPort(currentPort_);
            qd_.fillPoly(poly, pat);
            return true;
        }
        case 0xA8CB: { mem_.write32(cpu_.a[7], mem_.newHandle(10, true)); return true; } // _OpenPoly
        case 0xA8CC: return true; // _ClosePoly
        case 0xA8CD: { uint32_t h = cpu_.pop32(); if (h) mem_.disposeHandle(h); return true; } // _KillPoly
        case 0xA8CE: { // _OffsetPoly(poly, dh, dv)
            int16_t dv = static_cast<int16_t>(cpu_.pop16());
            int16_t dh = static_cast<int16_t>(cpu_.pop16());
            uint32_t poly = cpu_.pop32();
            uint32_t p = mem_.derefHandle(poly);
            if (p) {
                uint16_t sz = mem_.read16(p);
                if (sz >= 10) {
                    MacRect bb = mem_.readRect(p + 2);
                    bb.top += dv; bb.bottom += dv; bb.left += dh; bb.right += dh;
                    mem_.writeRect(p + 2, bb);
                    for (uint16_t off = 10; off + 4 <= sz; off += 4) {
                        MacPoint pt = mem_.readPoint(p + off);
                        pt.v += dv; pt.h += dh;
                        mem_.writePoint(p + off, pt);
                    }
                }
            }
            return true;
        }
        // Regions
        case 0xA8D2: { uint32_t rgn = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.frameRgn(rgn); return true; }
        case 0xA8D3: { uint32_t rgn = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.paintRgn(rgn); return true; }
        case 0xA8D4: { uint32_t rgn = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.eraseRgn(rgn); return true; }
        case 0xA8D6: {
            uint32_t patPtr = cpu_.pop32();
            uint32_t rgn = cpu_.pop32();
            Pattern pat{}; if (patPtr) mem_.readBytes(patPtr, pat.data(), 8);
            syncQuickDrawFromPort(currentPort_);
            qd_.fillRgn(rgn, pat);
            return true;
        }
        case 0xA8D7: { uint32_t rgn = cpu_.pop32(); syncQuickDrawFromPort(currentPort_); qd_.invertRgn(rgn); return true; }
        case 0xA817: { // _CopyMask(srcBits, maskBits, dstBits, srcRect, maskRect, dstRect)
            uint32_t dstRectPtr  = cpu_.pop32();
            uint32_t maskRectPtr = cpu_.pop32();
            uint32_t srcRectPtr  = cpu_.pop32();
            uint32_t dstBitsPtr  = cpu_.pop32();
            uint32_t maskBitsPtr = cpu_.pop32();
            uint32_t srcBitsPtr  = cpu_.pop32();
            syncQuickDrawFromPort(currentPort_);
            colorQD_.copyMask(currentPort_, srcBitsPtr, maskBitsPtr, dstBitsPtr,
                              mem_.readRect(srcRectPtr), mem_.readRect(maskRectPtr), mem_.readRect(dstRectPtr),
                              srcCopy, 0);
            return true;
        }
        case 0xAA51: { // _CopyDeepMask(srcBits, maskBits, dstBits, srcRect, maskRect, dstRect, mode, maskRgn)
            uint32_t maskRgn     = cpu_.pop32();
            int16_t mode         = static_cast<int16_t>(cpu_.pop16());
            uint32_t dstRectPtr  = cpu_.pop32();
            uint32_t maskRectPtr = cpu_.pop32();
            uint32_t srcRectPtr  = cpu_.pop32();
            uint32_t dstBitsPtr  = cpu_.pop32();
            uint32_t maskBitsPtr = cpu_.pop32();
            uint32_t srcBitsPtr  = cpu_.pop32();
            syncQuickDrawFromPort(currentPort_);
            colorQD_.copyMask(currentPort_, srcBitsPtr, maskBitsPtr, dstBitsPtr,
                              mem_.readRect(srcRectPtr), mem_.readRect(maskRectPtr), mem_.readRect(dstRectPtr),
                              mode, maskRgn);
            return true;
        }
        case 0xA8EC: { // _CopyBits(srcBits, dstBits, srcRect, dstRect, mode, maskRgn)
            uint32_t maskRgn    = cpu_.pop32();
            int16_t mode        = static_cast<int16_t>(cpu_.pop16());
            uint32_t dstRectPtr = cpu_.pop32();
            uint32_t srcRectPtr = cpu_.pop32();
            uint32_t dstBitsPtr = cpu_.pop32();
            uint32_t srcBitsPtr = cpu_.pop32();
            syncQuickDrawFromPort(currentPort_);
            colorQD_.copyBits(currentPort_, srcBitsPtr, dstBitsPtr,
                              mem_.readRect(srcRectPtr), mem_.readRect(dstRectPtr), mode, maskRgn);
            return true;
        }
        case 0xA8EF: { // _ScrollRect(r, dh, dv, updateRgn)
            /*uint32_t upd =*/ cpu_.pop32();
            int16_t dv = static_cast<int16_t>(cpu_.pop16());
            int16_t dh = static_cast<int16_t>(cpu_.pop16());
            uint32_t rPtr = cpu_.pop32();
            syncQuickDrawFromPort(currentPort_);
            qd_.scrollRect(mem_.readRect(rPtr), dh, dv);
            return true;
        }
        // QuickDraw Picture Traps (authentic Inside Mac: A8F2=PicComment, A8F3=Open, A8F4=Close, A8F5=Kill, A8F6=Draw)
        case 0xA8F2: { // _PicComment(kind: int16, dataSize: int16, dataHandle: Handle)
            cpu_.pop32(); cpu_.pop16(); cpu_.pop16();
            return true;
        }
        case 0xA8F3: { // _OpenPicture(picFrame) -> PicHandle
            uint32_t framePtr = cpu_.pop32();
            uint32_t h = mem_.newHandle(12, true);
            if (h && framePtr) {
                uint32_t p = mem_.derefHandle(h);
                mem_.write16(p + 0, 12);
                mem_.writeRect(p + 2, mem_.readRect(framePtr));
                mem_.write16(p + 10, 0x00FF);
            }
            mem_.write32(cpu_.a[7], h);
            return true;
        }
        case 0xA8F4: // _ClosePicture()
            return true;
        case 0xA8F5: { // _KillPicture(myPicture: PicHandle)
            uint32_t picH = cpu_.pop32();
            if (picH) mem_.disposeHandle(picH);
            return true;
        }
        case 0xA8F6: { // _DrawPicture(myPicture: PicHandle, dstRect: Rect*)
            uint32_t dstRectPtr = cpu_.pop32();
            uint32_t picH = cpu_.pop32();
            if (picH && dstRectPtr) {
                syncQuickDrawFromPort(currentPort_);
                PictDecoder::drawPicture(mem_, qd_, colorQD_, currentPort_, picH, mem_.readRect(dstRectPtr));
                syncPortFromQuickDraw(currentPort_);
            }
            return true;
        }
        case 0xA8F7: { // legacy _KillPicture fallback
            cpu_.pop32();
            return true;
        }
        // Color QuickDraw / GDevice / Palette / Port Helpers
        case 0xAA00: // _OpenCPort(port)
        case 0xAA01: { // _InitCPort(port)
            uint32_t port = cpu_.pop32();
            classicGrafPorts_.erase(port & 0x00FFFFFFu);
            int16_t scrW = static_cast<int16_t>(mem_.screenWidth());
            int16_t scrH = static_cast<int16_t>(mem_.screenHeight());
            colorQD_.initCGrafPort(port, {0, 0, scrH, scrW}, {0, 0, scrH, scrW});
            currentPort_ = port;
            if (qdGlobalsPtr_) mem_.write32(qdGlobalsPtr_, currentPort_);
            syncQuickDrawFromPort(currentPort_);
            return true;
        }
        case 0xA875: { // _SetPortBits(bm)
            uint32_t bm = cpu_.pop32();
            if (currentPort_ && bm) {
                uint8_t tmp[14];
                mem_.readBytes(bm, tmp, 14);
                mem_.writeBytes(currentPort_ + 2, tmp, 14);
                // If a classic B&W GrafPort borrows a CGrafPort's PixMap via _SetPortBits,
                // keep CGrafPort fgColor/bkColor index slots (+80/+84) at black(255)/white(0) so
                // ColorQD::blitCore never reads old bkColor=30 (hot magenta index!) as portFgIdx!
                if (classicGrafPorts_.count(currentPort_ & 0x00FFFFFFu)) {
                    if ((mem_.read16(currentPort_ + 6) & 0xC000u) == 0xC000u) {
                        mem_.write32(currentPort_ + 80, mem_.indexedColorMode() ? 255u : 33u);
                        mem_.write32(currentPort_ + 84, 0u);
                    } else {
                        mem_.write32(currentPort_ + 80, 30u); // restore classic whiteColor
                    }
                }
                syncQuickDrawFromPort(currentPort_);
            }
            return true;
        }
        case 0xA876: { // _PortSize(width, height)
            int16_t h = static_cast<int16_t>(cpu_.pop16());
            int16_t w = static_cast<int16_t>(cpu_.pop16());
            if (currentPort_) {
                MacRect pr = mem_.readRect(currentPort_ + 16);
                pr.right = static_cast<int16_t>(pr.left + w);
                pr.bottom = static_cast<int16_t>(pr.top + h);
                mem_.writeRect(currentPort_ + 16, pr);
                syncQuickDrawFromPort(currentPort_);
            }
            return true;
        }
        case 0xA877: { // _MovePortTo(leftGlobal, topGlobal)
            int16_t topG = static_cast<int16_t>(cpu_.pop16());
            int16_t leftG = static_cast<int16_t>(cpu_.pop16());
            if (currentPort_) {
                MacRect b = colorQD_.getPortBounds(currentPort_);
                int16_t bw = static_cast<int16_t>(b.width());
                int16_t bh = static_cast<int16_t>(b.height());
                colorQD_.setPortBounds(currentPort_, {static_cast<int16_t>(-topG), static_cast<int16_t>(-leftG),
                                                      static_cast<int16_t>(bh - topG), static_cast<int16_t>(bw - leftG)});
                syncQuickDrawFromPort(currentPort_);
            }
            return true;
        }
        case 0xA878: { // _SetOrigin(h, v)
            int16_t v = static_cast<int16_t>(cpu_.pop16());
            int16_t h = static_cast<int16_t>(cpu_.pop16());
            if (currentPort_) {
                MacRect pr = mem_.readRect(currentPort_ + 16);
                int16_t dh = static_cast<int16_t>(h - pr.left);
                int16_t dv = static_cast<int16_t>(v - pr.top);
                MacRect b = colorQD_.getPortBounds(currentPort_);
                colorQD_.setPortBounds(currentPort_, {static_cast<int16_t>(b.top + dv), static_cast<int16_t>(b.left + dh),
                                                      static_cast<int16_t>(b.bottom + dv), static_cast<int16_t>(b.right + dh)});
                mem_.writeRect(currentPort_ + 16, {v, h, static_cast<int16_t>(pr.bottom + dv), static_cast<int16_t>(pr.right + dh)});
                syncQuickDrawFromPort(currentPort_);
            }
            return true;
        }
        case 0xAA29: // _GetDeviceList() -> GDHandle
        case 0xAA2A: { // _GetMainDevice() -> GDHandle
            mem_.write32(cpu_.a[7], colorQD_.mainGDevice());
            return true;
        }
        case 0xAA32: { // _GetGDevice() -> GDHandle
            mem_.write32(cpu_.a[7], colorQD_.currentGDevice());
            return true;
        }
        case 0xAA27: { // _GetMaxDevice(globalRect) -> GDHandle
            cpu_.pop32();
            mem_.write32(cpu_.a[7], colorQD_.mainGDevice());
            return true;
        }
        case 0xAA2B: { // _GetNextDevice(curDevice) -> GDHandle
            uint32_t curGD = cpu_.pop32();
            uint32_t nextGD = 0;
            if (curGD) {
                uint32_t gd = mem_.derefHandle(curGD);
                if (gd) nextGD = mem_.read32(gd + 30);
            }
            mem_.write32(cpu_.a[7], nextGD);
            return true;
        }
        case 0xAA31: { // _SetGDevice(gd)
            uint32_t gd = cpu_.pop32();
            colorQD_.setGDevice(gd);
            mem_.write32(0x08A4, colorQD_.currentGDevice()); // TheGDevice
            return true;
        }
        case 0xAA2C: { // _TestDeviceAttribute(gdh, attribute) -> Boolean
            int16_t attr = static_cast<int16_t>(cpu_.pop16());
            uint32_t gd = cpu_.pop32();
            bool has = colorQD_.testDeviceAttribute(gd, attr);
            mem_.write16(cpu_.a[7], has ? 0x0100 : 0x0000);
            return true;
        }
        case 0xAA19: { // _GetForeColor(color: RGBColor*)
            uint32_t ptr = cpu_.pop32();
            if (ptr) {
                MacRGB16 c = colorQD_.getRGBForeColor(currentPort_);
                mem_.write16(ptr + 0, c.r);
                mem_.write16(ptr + 2, c.g);
                mem_.write16(ptr + 4, c.b);
            }
            return true;
        }
        case 0xAA1A: { // _GetBackColor(color: RGBColor*)
            uint32_t ptr = cpu_.pop32();
            if (ptr) {
                MacRGB16 c = colorQD_.getRGBBackColor(currentPort_);
                mem_.write16(ptr + 0, c.r);
                mem_.write16(ptr + 2, c.g);
                mem_.write16(ptr + 4, c.b);
            }
            return true;
        }
        case 0xAA02: { colorQD_.closeCGrafPort(cpu_.pop32()); return true; } // _CloseCPort(port)
        case 0xAA03: { mem_.write32(cpu_.a[7], colorQD_.newPixMap()); return true; } // _NewPixMap
        case 0xAA04: { colorQD_.disposePixMap(cpu_.pop32()); return true; } // _DisposPixMap
        case 0xAA05: { uint32_t dst = cpu_.pop32(), src = cpu_.pop32(); colorQD_.copyPixMap(src, dst); return true; } // _CopyPixMap
        case 0xAA06: { // _SetCPortPix(pm)
            uint32_t pm = cpu_.pop32();
            colorQD_.setCPortPix(currentPort_, pm);
            syncQuickDrawFromPort(currentPort_);
            return true;
        }
        case 0xAA2F: { // _NewGDevice(refNum, mode) -> GDHandle
            int32_t mode = static_cast<int32_t>(cpu_.pop32());
            int16_t refNum = static_cast<int16_t>(cpu_.pop16());
            mem_.write32(cpu_.a[7], colorQD_.newGDevice(refNum, mode));
            return true;
        }
        case 0xAA30: { colorQD_.disposeGDevice(cpu_.pop32()); return true; } // _DisposGDevice
        case 0xAA90: { colorQD_.initPalettes(); return true; } // _InitPalettes()
        case 0xAA91: { // _NewPalette(entries, srcColors, srcUsage, srcTolerance) -> PaletteHandle
            int16_t tol = static_cast<int16_t>(cpu_.pop16());
            int16_t usg = static_cast<int16_t>(cpu_.pop16());
            uint32_t ctab = cpu_.pop32();
            int16_t entries = static_cast<int16_t>(cpu_.pop16());
            mem_.write32(cpu_.a[7], colorQD_.newPalette(entries, ctab, usg, tol));
            return true;
        }
        case 0xAA92: { // _GetNewPalette(paletteID) -> PaletteHandle
            int16_t id = static_cast<int16_t>(cpu_.pop16());
            mem_.write32(cpu_.a[7], colorQD_.getNewPalette(id));
            return true;
        }
        case 0xAA93: { colorQD_.disposePalette(cpu_.pop32()); return true; } // _DisposePalette
        case 0xAA94: { colorQD_.activatePalette(cpu_.pop32()); return true; } // _ActivatePalette(srcWindow)
        case 0xAA95: { // _SetPalette(dstWindow, srcPalette, cUpdates)
            bool cUpd = (cpu_.pop16() & 0xFF00u) != 0;
            uint32_t pal = cpu_.pop32();
            uint32_t win = cpu_.pop32();
            colorQD_.setPalette(win, pal, cUpd);
            return true;
        }
        case 0xAA96: { uint32_t win = cpu_.pop32(); mem_.write32(cpu_.a[7], colorQD_.getPalette(win)); return true; } // _GetPalette
        case 0xAA97: { colorQD_.pmForeColor(currentPort_, static_cast<int16_t>(cpu_.pop16())); return true; } // _PmForeColor
        case 0xAA98: { colorQD_.pmBackColor(currentPort_, static_cast<int16_t>(cpu_.pop16())); return true; } // _PmBackColor
        case 0xAA99: { // _AnimateEntry(dstWin, dstEntry, srcRGB)
            uint32_t rgbPtr = cpu_.pop32();
            int16_t entry = static_cast<int16_t>(cpu_.pop16());
            uint32_t win = cpu_.pop32();
            MacRGB16 rgb = rgbPtr ? MacRGB16{mem_.read16(rgbPtr), mem_.read16(rgbPtr + 2), mem_.read16(rgbPtr + 4)} : MacRGB16{};
            colorQD_.animateEntry(win, entry, rgb);
            return true;
        }
        case 0xAA9A: { // _AnimatePalette(dstWin, srcCTab, srcIndex, dstEntry, dstLength)
            int16_t dstLen = static_cast<int16_t>(cpu_.pop16());
            int16_t dstEnt = static_cast<int16_t>(cpu_.pop16());
            int16_t srcIdx = static_cast<int16_t>(cpu_.pop16());
            uint32_t ctab  = cpu_.pop32();
            uint32_t win   = cpu_.pop32();
            colorQD_.animatePalette(win, ctab, srcIdx, dstEnt, dstLen);
            return true;
        }
        case 0xAA9B: { // _GetEntryColor(srcPalette, srcEntry, VAR dstRGB)
            uint32_t rgbPtr = cpu_.pop32();
            int16_t entry   = static_cast<int16_t>(cpu_.pop16());
            uint32_t pal    = cpu_.pop32();
            MacRGB16 rgb = colorQD_.getEntryColor(pal, entry);
            if (rgbPtr) {
                mem_.write16(rgbPtr + 0, rgb.r);
                mem_.write16(rgbPtr + 2, rgb.g);
                mem_.write16(rgbPtr + 4, rgb.b);
            }
            return true;
        }
        case 0xAA9C: { // _SetEntryColor(dstPalette, dstEntry, srcRGB)
            uint32_t rgbPtr = cpu_.pop32();
            int16_t entry   = static_cast<int16_t>(cpu_.pop16());
            uint32_t pal    = cpu_.pop32();
            if (rgbPtr) {
                colorQD_.setEntryColor(pal, entry, {mem_.read16(rgbPtr), mem_.read16(rgbPtr + 2), mem_.read16(rgbPtr + 4)});
            }
            return true;
        }
        case 0xAA9D: { // _GetEntryUsage(srcPalette, srcEntry, VAR dstUsage, VAR dstTolerance)
            uint32_t tolPtr = cpu_.pop32();
            uint32_t usgPtr = cpu_.pop32();
            int16_t entry   = static_cast<int16_t>(cpu_.pop16());
            uint32_t pal    = cpu_.pop32();
            int16_t usg = 0, tol = 0;
            colorQD_.getEntryUsage(pal, entry, usg, tol);
            if (usgPtr) mem_.write16(usgPtr, static_cast<uint16_t>(usg));
            if (tolPtr) mem_.write16(tolPtr, static_cast<uint16_t>(tol));
            return true;
        }
        case 0xAA9E: { // _SetEntryUsage(dstPalette, dstEntry, srcUsage, srcTolerance)
            int16_t tol   = static_cast<int16_t>(cpu_.pop16());
            int16_t usg   = static_cast<int16_t>(cpu_.pop16());
            int16_t entry = static_cast<int16_t>(cpu_.pop16());
            uint32_t pal  = cpu_.pop32();
            colorQD_.setEntryUsage(pal, entry, usg, tol);
            return true;
        }
        case 0xAA9F: { // _CTab2Palette(srcCTab, dstPalette, srcUsage, srcTolerance)
            int16_t tol  = static_cast<int16_t>(cpu_.pop16());
            int16_t usg  = static_cast<int16_t>(cpu_.pop16());
            uint32_t pal = cpu_.pop32();
            uint32_t ct  = cpu_.pop32();
            colorQD_.cTab2Palette(ct, pal, usg, tol);
            return true;
        }
        case 0xAAA0: { // _Palette2CTab(srcPalette, dstCTab)
            uint32_t ct  = cpu_.pop32();
            uint32_t pal = cpu_.pop32();
            colorQD_.palette2CTab(pal, ct);
            return true;
        }
        case 0xAAA1: { // _CopyPalette(srcPalette, dstPalette, srcEntry, dstEntry, dstLength)
            int16_t dstLen = static_cast<int16_t>(cpu_.pop16());
            int16_t dstEnt = static_cast<int16_t>(cpu_.pop16());
            int16_t srcEnt = static_cast<int16_t>(cpu_.pop16());
            uint32_t dstP  = cpu_.pop32();
            uint32_t srcP  = cpu_.pop32();
            colorQD_.copyPalette(srcP, dstP, srcEnt, dstEnt, dstLen);
            return true;
        }
        case 0xAAA2: return handlePaletteDispatch(); // _PaletteDispatch (HasDepth/SetDepth/SaveFore/RestoreFore/NSetPalette)
        case 0xAA39: { // _MakeITable(cTabH, iTabH, res)
            int16_t res  = static_cast<int16_t>(cpu_.pop16());
            uint32_t itH = cpu_.pop32();
            uint32_t ctH = cpu_.pop32();
            colorQD_.makeITable(ctH, itH, res);
            return true;
        }
        case 0xAA3F: { // _SetEntries(start, count, aTable)
            uint32_t tablePtr = cpu_.pop32();
            int16_t count = static_cast<int16_t>(cpu_.pop16());
            int16_t start = static_cast<int16_t>(cpu_.pop16());
            colorQD_.setEntries(start, count, tablePtr);
            return true;
        }
        case 0xAA49: { // _SaveEntries(srcTable, resultTable, selection)
            uint32_t sel = cpu_.pop32(), res = cpu_.pop32(), src = cpu_.pop32();
            colorQD_.saveEntries(src, res, sel);
            return true;
        }
        case 0xAA4A: { // _RestoreEntries(srcTable, dstTable, selection)
            uint32_t sel = cpu_.pop32(), dst = cpu_.pop32(), src = cpu_.pop32();
            colorQD_.restoreEntries(src, dst, sel);
            return true;
        }
        case 0xAA40: { // _QDError() -> int16
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(colorQD_.qdError()));
            return true;
        }
        case 0xAB1D: // _QDExtensions (Offscreen GWorld: 1/2/4/8/16/32-bit depths!)
            return handleQDExtensions();
        // Mac OS 7.5.5 HLE Web Browser Extension Traps (0xAE00..0xAE0A — non-conflicting!)
        case 0xAE00: { // _WebNavigate(urlPStringPtr)
            webUsedInApp_ = true;
            uint32_t strPtr = cpu_.pop32();
            std::string url = mem_.readPString(strPtr);
            if (url == "@back") web_.goBack();
            else if (url == "@forward") web_.goForward();
            else if (url == "@home") web_.goHome();
            else if (url == "@reload") web_.reload();
            else web_.navigate(url);
            webNeedsRepaint_ = true;
            return true;
        }
        case 0xAE01: { // _WebRender(viewportRectPtr)
            webUsedInApp_ = true;
            uint32_t rPtr = cpu_.pop32();
            web_.poll();
            webNeedsRepaint_ = false;
            syncQuickDrawFromPort(currentPort_);
            webViewportLocal_ = mem_.readRect(rPtr);
            const MacPoint& orig = qd_.state().origin;
            webViewportGlobal_ = {
                static_cast<int16_t>(webViewportLocal_.top + orig.v),
                static_cast<int16_t>(webViewportLocal_.left + orig.h),
                static_cast<int16_t>(webViewportLocal_.bottom + orig.v),
                static_cast<int16_t>(webViewportLocal_.right + orig.h)
            };
            web_.render(webViewportLocal_, true);
            snapshotWebEngineState();
            mem_.markDisplayDirty();
            return true;
        }
        case 0xAE02: { // _WebClick(localPtLong, viewportRectPtr)
            webUsedInApp_ = true;
            uint32_t rPtr = cpu_.pop32();
            uint32_t ptVal = cpu_.pop32();
            int16_t lv = static_cast<int16_t>((ptVal >> 16) & 0xFFFF);
            int16_t lh = static_cast<int16_t>(ptVal & 0xFFFF);
            syncQuickDrawFromPort(currentPort_);
            MacRect vp = mem_.readRect(rPtr);
            webViewportLocal_ = vp;
            const MacPoint& orig = qd_.state().origin;
            webViewportGlobal_ = {
                static_cast<int16_t>(vp.top + orig.v),
                static_cast<int16_t>(vp.left + orig.h),
                static_cast<int16_t>(vp.bottom + orig.v),
                static_cast<int16_t>(vp.right + orig.h)
            };
            if (vp.contains(lh, lv)) {
                bool dblClick = (ticks_ - lastWebClickTick_ <= 30) &&
                                std::abs(static_cast<int>(lh) - static_cast<int>(lastWebClickPt_.h)) <= 4 &&
                                std::abs(static_cast<int>(lv) - static_cast<int>(lastWebClickPt_.v)) <= 4;
                lastWebClickTick_ = ticks_;
                lastWebClickPt_ = {lv, lh};
                int vx = lh - vp.left;
                int vy = lv - vp.top;
                bool handled = web_.handleClick(vx, vy, vp, true);
                if (!handled) {
                    if (web_.beginTextSelection(vx, vy, vp, true, dblClick)) {
                        if (!mouseBtnDown_) {
                            web_.endTextSelection();
                        }
                    }
                } else if (!web_.isDraggingScrollbar() && web_.hasFocusedInput()) {
                    // Forward click/drag/double-click selection into focused HTML <input>/<textarea>/contenteditable!
                    if (web_.beginTextSelection(vx, vy, vp, true, dblClick)) {
                        if (!mouseBtnDown_) {
                            web_.endTextSelection();
                        }
                    }
                } else if (web_.hasTextSelection()) {
                    web_.clearTextSelection();
                }
                webNeedsRepaint_ = true;
                mem_.markDisplayDirty();
            }
            return true;
        }
        case 0xAE03: { // _WebScroll(deltaY: int16)
            webUsedInApp_ = true;
            int16_t dy = static_cast<int16_t>(cpu_.pop16());
            web_.scrollBy(dy);
            webNeedsRepaint_ = true;
            return true;
        }
        case 0xAE04: { // _WebGetURL(outPStringPtr)
            webUsedInApp_ = true;
            uint32_t strPtr = cpu_.pop32();
            if (strPtr) mem_.writePString(strPtr, web_.currentUrl(), 62);
            return true;
        }
        case 0xAE05: { // _WebToggleJS()
            webUsedInApp_ = true;
            web_.setJsEnabled(!web_.jsEnabled());
            web_.reload();
            webNeedsRepaint_ = true;
            return true;
        }
        case 0xAE06: { // _WebGetStatus(outPStringPtr)
            webUsedInApp_ = true;
            uint32_t strPtr = cpu_.pop32();
            if (strPtr) mem_.writePString(strPtr, web_.statusText(), 62);
            return true;
        }
        case 0xAE07: { // _WebKey(ascii: int16) -> D0 = 1 if consumed by focused HTML input, 0 otherwise
            webUsedInApp_ = true;
            uint8_t ch = static_cast<uint8_t>(cpu_.pop16() & 0xFF);
            bool shift = (lastKeyDownModifiers_ & 0x0200u) != 0;
            bool cmd   = (lastKeyDownModifiers_ & 0x0100u) != 0;
            bool used = web_.hasFocusedInput() && web_.handleKeyDown(ch, shift, cmd);
            if (used) webNeedsRepaint_ = true;
            cpu_.d[0] = used ? 1u : 0u;
            return true;
        }
        case 0xAE08: { // _WebPoll() -> D0 = 1 if async web load/image/video/selection updated, 0 otherwise
            webUsedInApp_ = true;
            if (pollWebEngineChanges()) webNeedsRepaint_ = true;
            cpu_.d[0] = webNeedsRepaint_ ? 1u : 0u;
            return true;
        }
        case 0xAE09: { // _WebSelectAll()
            webUsedInApp_ = true;
            if (webUrlFocused_) {
                webUrlSelAnchor_ = 0;
                webUrlCursorPos_ = webUrlEditText_.size();
            } else {
                web_.selectAllText();
            }
            webNeedsRepaint_ = true;
            mem_.markDisplayDirty();
            return true;
        }
        case 0xAE0A: { // _WebCopy() -> D0 = 1 if text copied to host clipboard + 68k scrap
            webUsedInApp_ = true;
            std::string sel;
            if (webUrlFocused_) {
                size_t lo = std::min(webUrlSelAnchor_, webUrlCursorPos_);
                size_t hi = std::max(webUrlSelAnchor_, webUrlCursorPos_);
                sel = (lo < hi) ? webUrlEditText_.substr(lo, hi - lo) : webUrlEditText_;
            } else {
                sel = web_.hasFocusedInput() ? web_.copyFocusedInput() : web_.selectedText();
            }
            if (!sel.empty()) {
                setHostClipboardText(sel);
                cpu_.d[0] = 1u;
            } else {
                cpu_.d[0] = 0u;
            }
            return true;
        }
        case 0xAE0B: { // _WebDrawUrlBar(rectPtr)
            webUsedInApp_ = true;
            uint32_t rPtr = cpu_.pop32();
            syncQuickDrawFromPort(currentPort_);
            drawWebUrlBar(mem_.readRect(rPtr));
            mem_.markDisplayDirty();
            return true;
        }
        case 0xAE0C: { // _WebFocusUrlBar(mode: int16: 0=unfocus, 1=click focus, 2=Cmd+L select-all)
            webUsedInApp_ = true;
            int16_t mode = static_cast<int16_t>(cpu_.pop16());
            focusWebUrlBar(mode);
            return true;
        }
        case 0xAE0D: { // _WebUrlKey(ascii: int16, modifiers: int16) -> D0 = action (0=unhandled, 1=edit, 2=nav, 3=cancel)
            webUsedInApp_ = true;
            uint16_t mods = cpu_.pop16();
            uint8_t ch = static_cast<uint8_t>(cpu_.pop16() & 0xFFu);
            int act = handleWebUrlKey(ch, mods);
            if (act != 0) mem_.markDisplayDirty();
            cpu_.d[0] = static_cast<uint32_t>(act);
            return true;
        }
        case 0xAE0E: { // _WebPaste()
            webUsedInApp_ = true;
            if (webUrlFocused_) {
                handleWebUrlKey('v', 0x0100u);
                mem_.markDisplayDirty();
            } else if (web_.hasFocusedInput()) {
                web_.pasteIntoFocusedInput(getHostClipboardText());
                webNeedsRepaint_ = true;
                mem_.markDisplayDirty();
            }
            return true;
        }
        case 0xAE0F: { // _WebToggleReader() -> D0 = 1 if Reader Mode active, 0 otherwise
            webUsedInApp_ = true;
            web_.toggleReaderMode();
            webNeedsRepaint_ = true;
            cpu_.d[0] = web_.isReaderMode() ? 1u : 0u;
            mem_.markDisplayDirty();
            return true;
        }
        case 0xA870: { // _LocalToGlobal(VAR pt)
            uint32_t ptPtr = cpu_.pop32();
            syncQuickDrawFromPort(currentPort_);
            MacPoint pt = mem_.readPoint(ptPtr);
            pt.h += qd_.state().origin.h;
            pt.v += qd_.state().origin.v;
            mem_.writePoint(ptPtr, pt);
            return true;
        }
        case 0xA871: { // _GlobalToLocal(VAR pt)
            uint32_t ptPtr = cpu_.pop32();
            syncQuickDrawFromPort(currentPort_);
            MacPoint pt = mem_.readPoint(ptPtr);
            pt.h -= qd_.state().origin.h;
            pt.v -= qd_.state().origin.v;
            mem_.writePoint(ptPtr, pt);
            return true;
        }
        case 0xA850: { // _InitCursor
            hasCustomCursor_ = false;
            webUrlHoverCursor_ = false;
            cursorHidden_ = false;
            cursorHideLevel_ = 0;
            cursorHiddenConsecutiveFrames_ = 0;
            return true;
        }
        case 0xA852: { // _HideCursor
            cursorHideLevel_--;
            return true;
        }
        case 0xA853: { // _ShowCursor
            if (cursorHideLevel_ < 0) cursorHideLevel_++;
            if (cursorHideLevel_ >= 0) {
                cursorHiddenConsecutiveFrames_ = 0;
                cursorHidden_ = false;
            }
            return true;
        }
        case 0xA856: // _ObscureCursor
            return true;
        case 0xA851: { // _SetCursor(crsr: Cursor*) — 68 bytes: data[16], mask[16], hotSpot(v,h)
            uint32_t ptr = cpu_.pop32() & 0x00FFFFFFu;
            if (ptr) {
                for (int r = 0; r < 16; ++r) {
                    customCursor_.data[r] = mem_.read16(ptr + static_cast<uint32_t>(r * 2));
                    customCursor_.mask[r] = mem_.read16(ptr + 32u + static_cast<uint32_t>(r * 2));
                }
                customCursor_.hotV = static_cast<int16_t>(mem_.read16(ptr + 64));
                customCursor_.hotH = static_cast<int16_t>(mem_.read16(ptr + 66));
                hasCustomCursor_ = true;
                webUrlHoverCursor_ = false;
            }
            return true;
        }
        case 0xA854:
        case 0xA855: { cpu_.pop32(); cpu_.pop32(); return true; } // _ShieldCursor(shieldRect, offsetPt)
        case 0xA8DA: return true; // _OpenRgn()
        case 0xA8DB: { cpu_.pop32(); return true; } // _CloseRgn(dstRgn)
        case 0xA8E0: { // _OffsetRgn(rgn, dh, dv)
            int16_t dv = static_cast<int16_t>(cpu_.pop16());
            int16_t dh = static_cast<int16_t>(cpu_.pop16());
            uint32_t rgn = cpu_.pop32();
            MacRect r = regionToRect(rgn);
            if (!r.empty()) {
                r.left += dh; r.right += dh; r.top += dv; r.bottom += dv;
                setRegionRect(rgn, r);
            }
            return true;
        }
        case 0xA8E1: { // _InsetRgn(rgn, dh, dv)
            int16_t dv = static_cast<int16_t>(cpu_.pop16());
            int16_t dh = static_cast<int16_t>(cpu_.pop16());
            uint32_t rgn = cpu_.pop32();
            MacRect r = regionToRect(rgn);
            if (!r.empty()) {
                r.left += dh; r.right -= dh; r.top += dv; r.bottom -= dv;
                if (r.left >= r.right || r.top >= r.bottom) r = {0, 0, 0, 0};
                setRegionRect(rgn, r);
            }
            return true;
        }
        case 0xA8E2: { // _EmptyRgn(rgn) -> Boolean
            MacRect r = regionToRect(cpu_.pop32());
            mem_.write16(cpu_.a[7], r.empty() ? 0x0100 : 0x0000);
            return true;
        }
        case 0xA8E3: { // _EqualRgn(rgnA, rgnB) -> Boolean
            MacRect b = regionToRect(cpu_.pop32()), a = regionToRect(cpu_.pop32());
            bool eq = (a.empty() && b.empty()) ||
                      (a.top == b.top && a.left == b.left && a.bottom == b.bottom && a.right == b.right);
            mem_.write16(cpu_.a[7], eq ? 0x0100 : 0x0000);
            return true;
        }
        case 0xA8E4: { // _SectRgn(srcA, srcB, dst)
            uint32_t dst = cpu_.pop32();
            MacRect b = regionToRect(cpu_.pop32());
            MacRect a = regionToRect(cpu_.pop32());
            MacRect out = {std::max(a.top, b.top), std::max(a.left, b.left),
                           std::min(a.bottom, b.bottom), std::min(a.right, b.right)};
            if (out.empty()) out = {0, 0, 0, 0};
            setRegionRect(dst, out);
            return true;
        }
        case 0xA8E5: { // _UnionRgn(srcA, srcB, dst)
            uint32_t dst = cpu_.pop32();
            MacRect b = regionToRect(cpu_.pop32());
            MacRect a = regionToRect(cpu_.pop32());
            MacRect out;
            if (a.empty()) out = b;
            else if (b.empty()) out = a;
            else out = {std::min(a.top, b.top), std::min(a.left, b.left),
                        std::max(a.bottom, b.bottom), std::max(a.right, b.right)};
            setRegionRect(dst, out);
            return true;
        }
        case 0xA8E6: { // _DiffRgn(srcA, srcB, dst)
            uint32_t dst = cpu_.pop32();
            MacRect b = regionToRect(cpu_.pop32());
            MacRect a = regionToRect(cpu_.pop32());
            if (a.empty() || (!b.empty() && a.left >= b.left && a.right <= b.right && a.top >= b.top && a.bottom <= b.bottom)) {
                setRegionRect(dst, {0, 0, 0, 0});
            } else {
                setRegionRect(dst, a);
            }
            return true;
        }
        case 0xA8E7: { // _XorRgn(srcA, srcB, dst)
            uint32_t dst = cpu_.pop32();
            MacRect b = regionToRect(cpu_.pop32());
            MacRect a = regionToRect(cpu_.pop32());
            if (a.top == b.top && a.left == b.left && a.bottom == b.bottom && a.right == b.right) {
                setRegionRect(dst, {0, 0, 0, 0});
            } else if (a.empty()) {
                setRegionRect(dst, b);
            } else if (b.empty()) {
                setRegionRect(dst, a);
            } else {
                setRegionRect(dst, {std::min(a.top, b.top), std::min(a.left, b.left),
                                    std::max(a.bottom, b.bottom), std::max(a.right, b.right)});
            }
            return true;
        }
        case 0xA8E8: { // _PtInRgn(pt, rgn) -> Boolean
            MacRect r = regionToRect(cpu_.pop32());
            uint32_t ptVal = cpu_.pop32();
            int16_t v = static_cast<int16_t>((ptVal >> 16) & 0xFFFF);
            int16_t h = static_cast<int16_t>(ptVal & 0xFFFF);
            mem_.write16(cpu_.a[7], r.contains(h, v) ? 0x0100 : 0x0000);
            return true;
        }
        case 0xA8E9: { // _RectInRgn(r, rgn) -> Boolean
            uint32_t rgn = cpu_.pop32(); uint32_t rPtr = cpu_.pop32();
            MacRect a = mem_.readRect(rPtr), b = regionToRect(rgn);
            bool hit = !a.empty() && !b.empty() &&
                       (a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top);
            mem_.write16(cpu_.a[7], hit ? 0x0100 : 0x0000);
            return true;
        }
        case 0xA8EA: { uint32_t p = cpu_.pop32(); if (p) mem_.zeroBytes(p, 52); return true; } // _SetStdProcs
        case 0xA8F9: // _MapPt(VAR pt, srcRect, dstRect)
        case 0xA8FA: // _MapRect(VAR r, srcRect, dstRect)
        case 0xA8FB: // _MapRgn(rgn, srcRect, dstRect)
        case 0xA8FC: { cpu_.pop32(); cpu_.pop32(); cpu_.pop32(); return true; } // _MapPoly
        case 0xA8FD: return handlePrGlue(); // _PrGlue (Printing Manager!)
        case 0xA886: { // _TextWidth(textBuf, firstByte, byteCount) -> int16
            int16_t count = static_cast<int16_t>(cpu_.pop16());
            int16_t first = static_cast<int16_t>(cpu_.pop16());
            uint32_t buf  = cpu_.pop32() & 0x00FFFFFFu;
            syncQuickDrawFromPort(currentPort_);
            int total = 0;
            if (buf && count > 0) {
                std::vector<uint8_t> bytes(static_cast<size_t>(count));
                mem_.readBytes(buf + static_cast<uint32_t>(first), bytes.data(), bytes.size());
                total = measureTextWidth(qd_.state().txFont, qd_.state().txSize, qd_.state().txFace,
                                         bytes.data(), bytes.size());
            }
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(total));
            return true;
        }
        case 0xA898: { // _GetPenState(VAR pnState) (18 bytes)
            uint32_t ptr = cpu_.pop32();
            if (ptr) {
                mem_.writePoint(ptr + 0, qd_.state().penLoc);
                mem_.writePoint(ptr + 4, {qd_.state().penH, qd_.state().penW});
                mem_.write16(ptr + 8, static_cast<uint16_t>(qd_.state().penMode));
                mem_.writeBytes(ptr + 10, qd_.state().penPat.data(), 8);
            }
            return true;
        }
        case 0xA899: { // _SetPenState(pnState)
            uint32_t ptr = cpu_.pop32();
            if (ptr) {
                qd_.state().penLoc  = mem_.readPoint(ptr + 0);
                MacPoint ps = mem_.readPoint(ptr + 4);
                qd_.state().penH    = ps.v;
                qd_.state().penW    = ps.h;
                qd_.state().penMode = static_cast<int16_t>(mem_.read16(ptr + 8));
                mem_.readBytes(ptr + 10, qd_.state().penPat.data(), 8);
                if (currentPort_) syncPortFromQuickDraw(currentPort_);
            }
            return true;
        }
        case 0xA8A6: { // _EqualRect(rect1, rect2) -> Boolean
            MacRect b = mem_.readRect(cpu_.pop32());
            MacRect a = mem_.readRect(cpu_.pop32());
            bool eq = (a.top == b.top && a.left == b.left && a.bottom == b.bottom && a.right == b.right);
            mem_.write16(cpu_.a[7], eq ? 0x0100 : 0x0000);
            return true;
        }
        case 0xA8AA: { // _SectRect(src1, src2, VAR dst) -> Boolean
            uint32_t dstPtr = cpu_.pop32();
            MacRect b = mem_.readRect(cpu_.pop32());
            MacRect a = mem_.readRect(cpu_.pop32());
            MacRect out = {std::max(a.top, b.top), std::max(a.left, b.left),
                           std::min(a.bottom, b.bottom), std::min(a.right, b.right)};
            bool ok = !out.empty();
            if (!ok) out = {0, 0, 0, 0};
            if (dstPtr) mem_.writeRect(dstPtr, out);
            mem_.write16(cpu_.a[7], ok ? 0x0100 : 0x0000);
            return true;
        }
        case 0xA8AB: { // _UnionRect(src1, src2, VAR dst)
            uint32_t dstPtr = cpu_.pop32();
            MacRect b = mem_.readRect(cpu_.pop32());
            MacRect a = mem_.readRect(cpu_.pop32());
            MacRect out = {std::min(a.top, b.top), std::min(a.left, b.left),
                           std::max(a.bottom, b.bottom), std::max(a.right, b.right)};
            if (dstPtr) mem_.writeRect(dstPtr, out);
            return true;
        }
        case 0xAA07: { mem_.write32(cpu_.a[7], colorQD_.newPixPat()); return true; } // _NewPixPat
        case 0xAA08: { colorQD_.disposePixPat(cpu_.pop32()); return true; } // _DisposPixPat
        case 0xAA0A: { colorQD_.penPixPat(currentPort_, cpu_.pop32()); return true; } // _PenPixPat
        case 0xAA0B: { colorQD_.backPixPat(currentPort_, cpu_.pop32()); return true; } // _BackPixPat
        case 0xAA0C: { int16_t id = static_cast<int16_t>(cpu_.pop16()); mem_.write32(cpu_.a[7], loadResourceHandle(fourCC("ppat"), id)); return true; }
        case 0xAA0D: { // _MakeRGBPat(ppat, myColor)
            uint32_t cPtr = cpu_.pop32();
            uint32_t ppH  = cpu_.pop32();
            if (cPtr) colorQD_.makeRGBPat(ppH, {mem_.read16(cPtr), mem_.read16(cPtr + 2), mem_.read16(cPtr + 4)});
            return true;
        }
        case 0xAA0E: { // _FillCRect(r, ppat)
            uint32_t ppat = cpu_.pop32();
            uint32_t rPtr = cpu_.pop32();
            (void)ppat;
            syncQuickDrawFromPort(currentPort_);
            if (rPtr) qd_.paintRect(mem_.readRect(rPtr));
            return true;
        }
        case 0xAA16: { // _SetCPixel(h, v, cPix)
            uint32_t cPtr = cpu_.pop32();
            int16_t v = static_cast<int16_t>(cpu_.pop16());
            int16_t h = static_cast<int16_t>(cpu_.pop16());
            if (cPtr) {
                MacRGB16 rgb{mem_.read16(cPtr), mem_.read16(cPtr + 2), mem_.read16(cPtr + 4)};
                syncQuickDrawFromPort(currentPort_);
                uint8_t idx = static_cast<uint8_t>(colorQD_.color2Index(rgb));
                qd_.setCPixelLocal(h, v, {static_cast<uint8_t>(rgb.r >> 8), static_cast<uint8_t>(rgb.g >> 8), static_cast<uint8_t>(rgb.b >> 8)}, idx);
            }
            return true;
        }
        case 0xAA17: { // _GetCPixel(h, v, VAR cPix)
            uint32_t cPtr = cpu_.pop32();
            int16_t v = static_cast<int16_t>(cpu_.pop16());
            int16_t h = static_cast<int16_t>(cpu_.pop16());
            if (cPtr) {
                syncQuickDrawFromPort(currentPort_);
                RGBColor c = qd_.getCPixelLocal(h, v);
                mem_.write16(cPtr + 0, static_cast<uint16_t>(c.r * 257u));
                mem_.write16(cPtr + 2, static_cast<uint16_t>(c.g * 257u));
                mem_.write16(cPtr + 4, static_cast<uint16_t>(c.b * 257u));
            }
            return true;
        }
        case 0xAA1B: { int16_t id = static_cast<int16_t>(cpu_.pop16()); mem_.write32(cpu_.a[7], loadResourceHandle(fourCC("crsr"), id)); return true; } // _GetCCursor
        case 0xAA1C: { // _SetCCursor(cCrsr: CCrsrHandle) — decode 68k 'crsr' 1-bit data/mask/hotspot!
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            if (h) {
                uint32_t p = mem_.derefHandle(h) & 0x00FFFFFFu;
                uint32_t sz = mem_.getHandleSize(h);
                if (p && sz >= 88u && p + 88u <= RAM_SIZE) {
                    // Authentic Inside Macintosh CCrsr layout:
                    // +0 crsrType (0x8001/0x8000), +20 crsr1Data[16], +52 crsrMask[16], +84 crsrHotSpot(v,h)
                    for (int r = 0; r < 16; ++r) {
                        customCursor_.data[r] = mem_.read16(p + 20u + static_cast<uint32_t>(r * 2));
                        customCursor_.mask[r] = mem_.read16(p + 52u + static_cast<uint32_t>(r * 2));
                    }
                    customCursor_.hotV = static_cast<int16_t>(mem_.read16(p + 84u));
                    customCursor_.hotH = static_cast<int16_t>(mem_.read16(p + 86u));
                    hasCustomCursor_ = true;
                }
            }
            return true;
        }
        case 0xAA1E: { int16_t id = static_cast<int16_t>(cpu_.pop16()); mem_.write32(cpu_.a[7], loadResourceHandle(fourCC("cicn"), id)); return true; } // _GetCIcon
        case 0xAA1F: { // _PlotCIcon(theRect, theIcon)
            uint32_t iconH = cpu_.pop32();
            uint32_t rPtr  = cpu_.pop32();
            if (iconH && rPtr) {
                syncQuickDrawFromPort(currentPort_);
                colorQD_.plotCIcon(currentPort_, mem_.readRect(rPtr), iconH);
            }
            return true;
        }
        case 0xAA21: { // _OpColor(color)
            uint32_t ptr = cpu_.pop32();
            if (ptr) colorQD_.setOpColor(currentPort_, {mem_.read16(ptr), mem_.read16(ptr + 2), mem_.read16(ptr + 4)});
            return true;
        }
        case 0xAA22: { // _HiliteColor(color)
            uint32_t ptr = cpu_.pop32();
            if (ptr) colorQD_.setHiliteColor(currentPort_, {mem_.read16(ptr), mem_.read16(ptr + 2), mem_.read16(ptr + 4)});
            return true;
        }
        case 0xAA24: { colorQD_.disposeCTable(cpu_.pop32()); return true; } // _DisposeCTable
        case 0xAA25: // _DisposCIcon
        case 0xAA26: { uint32_t h = cpu_.pop32(); if (h) mem_.disposeHandle(h); return true; } // _DisposCCursor
        case 0xAA28: { mem_.write32(cpu_.a[7], colorQD_.nextCTSeed()); return true; } // _GetCTSeed() -> long
        case 0xAA2D: { // _SetDeviceAttribute(gdh, attr, val)
            bool val = (cpu_.pop16() & 0xFF00u) != 0;
            int16_t attr = static_cast<int16_t>(cpu_.pop16());
            uint32_t gd = cpu_.pop32();
            colorQD_.setDeviceAttribute(gd, attr, val);
            return true;
        }
        case 0xAA2E: { // _InitGDevice(qdRefNum, mode, gdh)
            uint32_t gd = cpu_.pop32();
            int32_t mode = static_cast<int32_t>(cpu_.pop32());
            int16_t refNum = static_cast<int16_t>(cpu_.pop16());
            colorQD_.initGDevice(refNum, mode, gd);
            return true;
        }
        case 0xAA33: { // _Color2Index(myColor: RGBColor*) -> long
            uint32_t cPtr = cpu_.pop32();
            MacRGB16 rgb = cPtr ? MacRGB16{mem_.read16(cPtr), mem_.read16(cPtr + 2), mem_.read16(cPtr + 4)} : MacRGB16{};
            mem_.write32(cpu_.a[7], colorQD_.color2Index(rgb));
            return true;
        }
        case 0xAA34: { // _Index2Color(index: long, VAR aColor: RGBColor*)
            uint32_t cPtr = cpu_.pop32();
            uint32_t idx  = cpu_.pop32();
            if (cPtr) {
                MacRGB16 rgb = colorQD_.index2Color(idx);
                mem_.write16(cPtr + 0, rgb.r);
                mem_.write16(cPtr + 2, rgb.g);
                mem_.write16(cPtr + 4, rgb.b);
            }
            return true;
        }
        case 0xAA35: { // _InvertColor(VAR myColor: RGBColor*)
            uint32_t cPtr = cpu_.pop32();
            if (cPtr) {
                MacRGB16 rgb{mem_.read16(cPtr), mem_.read16(cPtr + 2), mem_.read16(cPtr + 4)};
                colorQD_.invertColor(rgb);
                mem_.write16(cPtr + 0, rgb.r);
                mem_.write16(cPtr + 2, rgb.g);
                mem_.write16(cPtr + 4, rgb.b);
            }
            return true;
        }
        case 0xAA36: { // _RealColor(color: RGBColor*) -> Boolean
            uint32_t cPtr = cpu_.pop32();
            MacRGB16 rgb = cPtr ? MacRGB16{mem_.read16(cPtr), mem_.read16(cPtr + 2), mem_.read16(cPtr + 4)} : MacRGB16{};
            mem_.write16(cpu_.a[7], colorQD_.realColor(rgb) ? 0x0100 : 0x0000);
            return true;
        }
        case 0xAA18: // _GetCTable(ctID) -> CTabHandle (authentic trap number!)
        case 0xAA42: { // legacy alias
            int16_t ctID = static_cast<int16_t>(cpu_.pop16());
            mem_.write32(cpu_.a[7], colorQD_.getCTable(ctID));
            return true;
        }
        case 0xAA48: { // _GetCWMgrPort(VAR wMgrCPort)
            uint32_t ptr = cpu_.pop32();
            if (ptr) mem_.write32(ptr, screenPort_);
            return true;
        }
        case 0xA861: { // _Random() -> int16
            uint32_t seed = mem_.read32(lm::RndSeed);
            if (seed == 0) seed = 1;
            seed = seed * 16807u % 2147483647u;
            mem_.write32(lm::RndSeed, seed);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(seed & 0xFFFF));
            return true;
        }
        case 0xA862: { // _ForeColor(color: LongInt)
            int32_t cid = static_cast<int32_t>(cpu_.pop32());
            if (currentPort_ && (!colorQD_.isColorPort(currentPort_) || classicGrafPorts_.count(currentPort_ & 0x00FFFFFFu))) {
                mem_.write32(currentPort_ + 76, static_cast<uint32_t>(cid));
            }
            colorQD_.setOldForeColor(currentPort_, cid);
            return true;
        }
        case 0xA863: { // _BackColor(color: LongInt)
            int32_t cid = static_cast<int32_t>(cpu_.pop32());
            if (currentPort_ && (!colorQD_.isColorPort(currentPort_) || classicGrafPorts_.count(currentPort_ & 0x00FFFFFFu))) {
                mem_.write32(currentPort_ + 80, static_cast<uint32_t>(cid));
            }
            colorQD_.setOldBackColor(currentPort_, cid);
            return true;
        }
        case 0xAA14: { // _RGBForeColor(color: RGBColor*)
            uint32_t ptr = cpu_.pop32();
            if (ptr) colorQD_.setRGBForeColor(currentPort_, {mem_.read16(ptr), mem_.read16(ptr + 2), mem_.read16(ptr + 4)});
            return true;
        }
        case 0xAA15: { // _RGBBackColor(color: RGBColor*)
            uint32_t ptr = cpu_.pop32();
            if (ptr) colorQD_.setRGBBackColor(currentPort_, {mem_.read16(ptr), mem_.read16(ptr + 2), mem_.read16(ptr + 4)});
            return true;
        }
        case 0xA8FE: // _InitFonts
            fScaleDisable_ = false;
            mem_.write8(0x0A63, 0); // FScaleDisable low-mem
            return true;
        case 0xA834: { // _SetFScaleDisable(fscaleDisable: Boolean)
            uint16_t flag = cpu_.pop16();
            fScaleDisable_ = ((flag & 0xFF00u) != 0) || ((flag & 0x00FFu) != 0);
            mem_.write8(0x0A63, fScaleDisable_ ? 1 : 0);
            return true;
        }
        case 0xA8FF: { // _GetFName / GetFontName(fnum: int16, VAR name: Str255)
            uint32_t namePtr = cpu_.pop32() & 0x00FFFFFFu;
            int16_t fnum = static_cast<int16_t>(cpu_.pop16());
            if (namePtr) {
                mem_.writePString(namePtr, resolveFontName(fnum));
            }
            return true;
        }
        case 0xA900: { // _GetFNum(name: Str255, VAR theNum: int16)
            uint32_t numPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t namePtr = cpu_.pop32() & 0x00FFFFFFu;
            int16_t fnum = namePtr ? resolveFontNum(mem_.readPString(namePtr)) : 0;
            if (numPtr) mem_.write16(numPtr, static_cast<uint16_t>(fnum));
            return true;
        }
        case 0xA901: { // _FMSwapFont(inRec: FMInput) -> FMOutPtr
            uint32_t inPtr = cpu_.pop32() & 0x00FFFFFFu;
            int16_t family = 0;
            int16_t size = 12;
            uint8_t face = 0;
            int16_t inNumV = 1, inNumH = 1, inDenV = 1, inDenH = 1;
            if (inPtr && inPtr + 16u <= RAM_SIZE) {
                family = static_cast<int16_t>(mem_.read16(inPtr + 0));
                size   = static_cast<int16_t>(mem_.read16(inPtr + 2));
                face   = mem_.read8(inPtr + 4);
                inNumV = static_cast<int16_t>(mem_.read16(inPtr + 8));
                inNumH = static_cast<int16_t>(mem_.read16(inPtr + 10));
                inDenV = static_cast<int16_t>(mem_.read16(inPtr + 12));
                inDenH = static_cast<int16_t>(mem_.read16(inPtr + 14));
            }
            if (size <= 0) size = 12;
            if (inNumV <= 0) inNumV = 1;
            if (inNumH <= 0) inNumH = 1;
            if (inDenV <= 0) inDenV = 1;
            if (inDenH <= 0) inDenH = 1;
            if (!fmOutPtr_) fmOutPtr_ = mem_.newPtr(32, true);
            if (fmOutPtr_) {
                int16_t asc = 0, desc = 0, widMax = 0, lead = 0;
                computeFontInfo(family, size, face, asc, desc, widMax, lead);
                int16_t resId = static_cast<int16_t>((family << 7) | (size & 0x7F));
                uint32_t fontH = loadResourceHandle(fourCC("NFNT"), resId);
                if (!fontH) fontH = loadResourceHandle(fourCC("FONT"), resId);
                int16_t natSize = (family == FONT_MONACO || family == 22) ? 9 : 12;
                int16_t outNumV = fScaleDisable_ ? 1 : static_cast<int16_t>(size * inNumV);
                int16_t outNumH = fScaleDisable_ ? 1 : static_cast<int16_t>(size * inNumH);
                int16_t outDenV = fScaleDisable_ ? 1 : static_cast<int16_t>(natSize * inDenV);
                int16_t outDenH = fScaleDisable_ ? 1 : static_cast<int16_t>(natSize * inDenH);
                if (!fScaleDisable_ && size == natSize && inNumV == inDenV && inNumH == inDenH) {
                    outNumV = outNumH = outDenV = outDenH = 1;
                }
                int8_t extra = 0;
                if (face & 0x20u) extra -= 1; // condense
                if (face & 0x40u) extra += 1; // extend
                mem_.write16(fmOutPtr_ + 0, 0); // errNum = noErr
                mem_.write32(fmOutPtr_ + 2, fontH);
                mem_.write8(fmOutPtr_ + 6, (face & 0x01u) ? 1 : 0); // boldPixels
                mem_.write8(fmOutPtr_ + 7, (face & 0x02u) ? 1 : 0); // italicPixels
                mem_.write8(fmOutPtr_ + 8, 1);                       // ulOffset
                mem_.write8(fmOutPtr_ + 9, (face & 0x10u) ? 1 : 0); // ulShadow
                mem_.write8(fmOutPtr_ + 10, 1);                      // ulThick
                mem_.write8(fmOutPtr_ + 11, (face & 0x18u) ? 1 : 0); // shadowPixels
                mem_.write8(fmOutPtr_ + 12, static_cast<uint8_t>(extra));
                mem_.write8(fmOutPtr_ + 13, static_cast<uint8_t>(std::clamp<int>(asc, 1, 255)));
                mem_.write8(fmOutPtr_ + 14, static_cast<uint8_t>(std::clamp<int>(desc, 0, 255)));
                mem_.write8(fmOutPtr_ + 15, static_cast<uint8_t>(std::clamp<int>(widMax, 1, 255)));
                mem_.write8(fmOutPtr_ + 16, static_cast<uint8_t>(std::clamp<int>(lead, 0, 127)));
                mem_.write8(fmOutPtr_ + 17, face);
                mem_.write16(fmOutPtr_ + 18, static_cast<uint16_t>(outNumV));
                mem_.write16(fmOutPtr_ + 20, static_cast<uint16_t>(outNumH));
                mem_.write16(fmOutPtr_ + 22, static_cast<uint16_t>(outDenV));
                mem_.write16(fmOutPtr_ + 24, static_cast<uint16_t>(outDenH));
            }
            mem_.write32(cpu_.a[7], fmOutPtr_);
            return true;
        }
        case 0xA902: { // _RealFont(fontNum: int16, size: int16) -> Boolean
            int16_t size = static_cast<int16_t>(cpu_.pop16());
            int16_t fontNum = static_cast<int16_t>(cpu_.pop16());
            mem_.write16(cpu_.a[7], isRealFont(fontNum, size) ? 0x0100 : 0x0000);
            return true;
        }
    }
    return false;
}

bool Toolbox::handleWindowTrap(uint16_t op) {
    switch (op) {
        case 0xA912: // _InitWindows
            windows_.clear();
            redrawDesktopAndWindows();
            return true;

        case 0xA917: { // _GetWRefCon(theWindow) -> long
            uint32_t wp = cpu_.pop32();
            HLEWindow* w = findWindowByPtr(wp);
            mem_.write32(cpu_.a[7], w ? w->refCon : 0);
            return true;
        }
        case 0xA918: { // _SetWRefCon(theWindow, data)
            uint32_t data = cpu_.pop32();
            uint32_t wp = cpu_.pop32();
            if (HLEWindow* w = findWindowByPtr(wp)) w->refCon = data;
            return true;
        }
        case 0xA80A: { // _GetWVariant(theWindow) -> int16
            uint32_t wp = cpu_.pop32();
            HLEWindow* w = findWindowByPtr(wp);
            mem_.write16(cpu_.a[7], w ? static_cast<uint16_t>(w->procID & 0x0F) : 0);
            return true;
        }
        case 0xA908: { // _ShowHide(theWindow, showFlag: Boolean)
            bool show = (cpu_.pop16() & 0xFF00) != 0;
            uint32_t wPtr = cpu_.pop32();
            if (auto* d = findDialogByPtr(wPtr)) d->visible = show;
            if (auto* w = findWindowByPtr(wPtr)) {
                w->visible = show;
                mem_.write8(w->ptr + 110, show ? 1 : 0);
                if (show) {
                    w->needsUpdate = true;
                    if (findDialogByPtr(wPtr)) drawDialog(wPtr);
                    else { drawWindowChrome(*w, (w == frontWindow()), !w->frameDrawn); w->frameDrawn = true; }
                } else {
                    redrawDesktopAndWindows();
                }
            }
            return true;
        }
        case 0xA921: { // _SendBehind(theWindow, behindWindow)
            uint32_t behind = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t wPtr = cpu_.pop32() & 0x00FFFFFFu;
            auto it = std::find_if(windows_.begin(), windows_.end(), [wPtr](const HLEWindow& x) { return x.ptr == wPtr; });
            if (it != windows_.end()) {
                HLEWindow copy = *it;
                windows_.erase(it);
                if (behind == 0) {
                    windows_.insert(windows_.begin(), copy);
                } else {
                    auto bit = std::find_if(windows_.begin(), windows_.end(), [behind](const HLEWindow& x) { return x.ptr == behind; });
                    windows_.insert(bit, copy);
                }
                redrawDesktopAndWindows();
            }
            return true;
        }
        case 0xA905: { // _DragGrayRgn(theRgn, startPt, limitRect, slopRect, axis, actionProc) -> long
            // Consume any queued mouseUp so tear-off / region drag sees final drop position
            while (!events_.empty() && events_.front().what == MacEventWhat::mouseUp) {
                mousePos_ = events_.front().where;
                mouseBtnDown_ = false;
                events_.pop_front();
            }
            if (mouseBtnDown_ && mdefDepth_ == 0) {
                cpu_.pc = (cpu_.pc - 2) & 0x00FFFFFFu;
                idleYieldFrame_ = true;
                cpu_.requestYield();
                return true;
            }
            cpu_.pop32(); // actionProc
            int16_t axis = static_cast<int16_t>(cpu_.pop16());
            cpu_.pop32(); // slopRect
            cpu_.pop32(); // limitRect
            uint32_t startPt = cpu_.pop32();
            cpu_.pop32(); // theRgn
            int16_t sv = static_cast<int16_t>((startPt >> 16) & 0xFFFF);
            int16_t sh = static_cast<int16_t>(startPt & 0xFFFF);
            int16_t dv = (axis == 1) ? 0 : static_cast<int16_t>(mousePos_.v - sv);
            int16_t dh = (axis == 2) ? 0 : static_cast<int16_t>(mousePos_.h - sh);
            uint32_t delta = (static_cast<uint32_t>(static_cast<uint16_t>(dv)) << 16) |
                             static_cast<uint16_t>(dh);
            mem_.write32(cpu_.a[7], delta);
            return true;
        }
        case 0xA927: // _InvalRgn(badRgn)
        case 0xA929: { // _ValidRgn(goodRgn)
            cpu_.pop32();
            if (op == 0xA927) {
                if (auto* w = findWindowByPtr(currentPort_)) w->needsUpdate = true;
            }
            return true;
        }
        case 0xA913: // _NewWindow
        case 0xAA45: { // _NewCWindow(wStorage, boundsRect, title, visible, procID, behind, goAwayFlag, refCon) -> WindowPtr
            uint32_t refCon     = cpu_.pop32();
            bool goAway         = (cpu_.pop16() & 0xFF00) != 0;
            uint32_t behind     = cpu_.pop32();
            int16_t procID      = static_cast<int16_t>(cpu_.pop16());
            bool visible        = (cpu_.pop16() & 0xFF00) != 0;
            uint32_t titlePtr   = cpu_.pop32();
            uint32_t boundsPtr  = cpu_.pop32();
            uint32_t wStorage   = cpu_.pop32();
            (void)behind;

            bool isColor = (op == 0xAA45) || colorQD640Active_;
            uint32_t wPtr = wStorage ? (wStorage & 0x00FFFFFFu) : mem_.newPtr(156, true);
            MacRect content = mem_.readRect(boundsPtr);
            MacRect localPort = {0, 0, static_cast<int16_t>(content.height()), static_cast<int16_t>(content.width())};
            MacRect portBounds = {
                static_cast<int16_t>(-content.top),
                static_cast<int16_t>(-content.left),
                static_cast<int16_t>(static_cast<int>(mem_.screenHeight()) - content.top),
                static_cast<int16_t>(static_cast<int>(mem_.screenWidth()) - content.left)
            };
            initGrafPortStruct(wPtr, portBounds, localPort, isColor);
            mem_.write16(wPtr + 108, 8); // windowKind = userKind (8)
            mem_.write8(wPtr + 110, visible ? 1 : 0);
            mem_.write8(wPtr + 111, 1);
            mem_.write8(wPtr + 112, goAway ? 1 : 0);
            {
                int16_t bp = static_cast<int16_t>(procID & 0x000Fu);
                int16_t th = (procID >= 2048 || procID == 544) ? 11 : ((bp == 1 || bp == 2 || bp == 3) ? 0 : 19);
                MacRect strucR = {static_cast<int16_t>(content.top - th), static_cast<int16_t>(content.left - 1),
                                  static_cast<int16_t>(content.bottom + 1), static_cast<int16_t>(content.right + 1)};
                mem_.write32(wPtr + 114, createRectRegion(strucR));  // strucRgn
                mem_.write32(wPtr + 118, createRectRegion(content)); // contRgn
                mem_.write32(wPtr + 122, createRectRegion(content)); // updateRgn
            }
            mem_.write32(wPtr + 148, refCon);

            HLEWindow w;
            w.ptr = wPtr;
            w.contentRect = content;
            w.title = titlePtr ? mem_.readPString(titlePtr) : "";
            w.visible = visible;
            w.hilited = true;
            w.hasGoAway = goAway;
            w.procID = procID;
            w.refCon = refCon;
            w.needsUpdate = true;
            w.isColorPort = isColor;

            for (auto& existing : windows_) existing.hilited = false;
            windows_.push_back(w);
            initWindowDefProc(windows_.back());
            mem_.write32(lm::WindowList, wPtr);

            if (visible) {
                drawWindowChrome(windows_.back(), true, true);
                windows_.back().frameDrawn = true;
                if (mem_.read16(lm::MBarHeight) != 0) drawAppMenuBar();
            }

            mem_.write32(cpu_.a[7], wPtr);
            return true;
        }

        case 0xA9BD: // _GetNewWindow(windowID, wStorage, behind) -> WindowPtr
        case 0xAA46: { // _GetNewCWindow(windowID, wStorage, behind) -> CWindowPtr
            uint32_t behind   = cpu_.pop32();
            uint32_t wStorage = cpu_.pop32();
            int16_t  winID    = static_cast<int16_t>(cpu_.pop16());
            (void)behind;

            // Read from live RAM resource handle first so in-RAM WIND patches are honored!
            std::vector<uint8_t> tmplBytes;
            if (uint32_t wh = loadResourceHandle(fourCC("WIND"), winID)) {
                uint32_t wp = mem_.derefHandle(wh);
                uint32_t wsz = mem_.getHandleSize(wh);
                if (wp && wsz >= 18) {
                    tmplBytes.resize(wsz);
                    mem_.readBytes(wp, tmplBytes.data(), wsz);
                }
            } else if (const ResourceEntry* res = findAppResource(fourCC("WIND"), winID); res && res->data.size() >= 18) {
                tmplBytes = res->data;
            }
            MacRect content = {44, 40, 290, 470};
            std::string title = "Untitled";
            int16_t procID = 0;
            bool visible = true;
            bool goAway = true;
            uint32_t refCon = 0;

            if (tmplBytes.size() >= 18) {
                auto rd16 = [&](size_t o) -> int16_t {
                    return static_cast<int16_t>((tmplBytes[o] << 8) | tmplBytes[o + 1]);
                };
                content.top    = rd16(0);
                content.left   = rd16(2);
                content.bottom = rd16(4);
                content.right  = rd16(6);
                procID = rd16(8);
                visible = (rd16(10) != 0);
                goAway  = (rd16(12) != 0);
                refCon  = (static_cast<uint32_t>(tmplBytes[14]) << 24) |
                          (static_cast<uint32_t>(tmplBytes[15]) << 16) |
                          (static_cast<uint32_t>(tmplBytes[16]) << 8) |
                           static_cast<uint32_t>(tmplBytes[17]);
                if (tmplBytes.size() > 18) {
                    uint8_t tlen = tmplBytes[18];
                    if (static_cast<size_t>(19 + tlen) <= tmplBytes.size()) {
                        title.assign(reinterpret_cast<const char*>(&tmplBytes[19]), tlen);
                    }
                    size_t posOff = (19u + tlen + 1u) & ~1u;
                    if (posOff + 2 <= tmplBytes.size()) {
                        uint16_t autoPos = static_cast<uint16_t>((tmplBytes[posOff] << 8) | tmplBytes[posOff + 1]);
                        if (autoPos == 0x280A || autoPos == 0x300A || autoPos == 0xA80A ||
                            autoPos == 0xB00A || autoPos == 0x680A || autoPos == 0x700A) {
                            int16_t ww = content.width(), wh = content.height();
                            int16_t sw = static_cast<int16_t>(mem_.screenWidth());
                            int16_t sh = static_cast<int16_t>(mem_.screenHeight());
                            int16_t nl = static_cast<int16_t>(std::max(0, (sw - ww) / 2));
                            int16_t nt = static_cast<int16_t>(std::max(24, (sh - wh) / 2));
                            content = {nt, nl, static_cast<int16_t>(nt + wh), static_cast<int16_t>(nl + ww)};
                        }
                    }
                }
            }

            bool isColor = (op == 0xAA46) || colorQD640Active_;
            uint32_t wPtr = wStorage ? (wStorage & 0x00FFFFFFu) : mem_.newPtr(156, true);
            MacRect localPort = {0, 0, static_cast<int16_t>(content.height()), static_cast<int16_t>(content.width())};
            MacRect portBounds = {
                static_cast<int16_t>(-content.top),
                static_cast<int16_t>(-content.left),
                static_cast<int16_t>(static_cast<int>(mem_.screenHeight()) - content.top),
                static_cast<int16_t>(static_cast<int>(mem_.screenWidth()) - content.left)
            };
            initGrafPortStruct(wPtr, portBounds, localPort, isColor);
            mem_.write16(wPtr + 108, 8);
            mem_.write8(wPtr + 110, visible ? 1 : 0);
            mem_.write8(wPtr + 111, 1);
            mem_.write8(wPtr + 112, goAway ? 1 : 0);
            {
                int16_t bp = static_cast<int16_t>(procID & 0x000Fu);
                int16_t th = (procID >= 2048 || procID == 544) ? 11 : ((bp == 1 || bp == 2 || bp == 3) ? 0 : 19);
                MacRect strucR = {static_cast<int16_t>(content.top - th), static_cast<int16_t>(content.left - 1),
                                  static_cast<int16_t>(content.bottom + 1), static_cast<int16_t>(content.right + 1)};
                mem_.write32(wPtr + 114, createRectRegion(strucR));  // strucRgn
                mem_.write32(wPtr + 118, createRectRegion(content)); // contRgn
                mem_.write32(wPtr + 122, createRectRegion(content)); // updateRgn
            }
            mem_.write32(wPtr + 148, refCon);

            HLEWindow w;
            w.ptr = wPtr;
            w.contentRect = content;
            w.title = title;
            w.visible = visible;
            w.hilited = true;
            w.hasGoAway = goAway;
            w.procID = procID;
            w.refCon = refCon;
            w.needsUpdate = true;
            w.isColorPort = isColor;

            for (auto& existing : windows_) existing.hilited = false;
            windows_.push_back(w);
            initWindowDefProc(windows_.back());
            mem_.write32(lm::WindowList, wPtr);
            if (visible) {
                drawWindowChrome(windows_.back(), true, true);
                windows_.back().frameDrawn = true;
                if (mem_.read16(lm::MBarHeight) != 0) drawAppMenuBar();
            }

            mem_.write32(cpu_.a[7], wPtr);
            return true;
        }

        case 0xA914: // _DisposWindow
        case 0xA92D: { // _CloseWindow
            uint32_t wPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (growTrack_.active && growTrack_.windowPtr == wPtr) growTrack_ = {};
            if (dragTrack_.active && dragTrack_.windowPtr == wPtr) dragTrack_ = {};
            if (auto* w = findWindowByPtr(wPtr)) {
                if (w->wdefHandle && !w->wdefFailed && wdefDepth_ == 0) {
                    callWindowDefProc(*w, 4 /*wDispose*/, 0);
                }
                if (w->titleHandle) mem_.disposeHandle(w->titleHandle);
            }
            windows_.erase(std::remove_if(windows_.begin(), windows_.end(),
                [wPtr](const HLEWindow& w) { return w.ptr == wPtr; }), windows_.end());
            if (op == 0xA914) mem_.disposePtr(wPtr);
            redrawDesktopAndWindows();
            return true;
        }

        case 0xA915: { // _ShowWindow
            uint32_t wPtr = cpu_.pop32();
            if (auto* d = findDialogByPtr(wPtr)) d->visible = true;
            if (auto* w = findWindowByPtr(wPtr)) {
                w->visible = true;
                mem_.write8(w->ptr + 110, 1);
                if (findDialogByPtr(wPtr)) drawDialog(wPtr);
                else { drawWindowChrome(*w, (w == frontWindow()), !w->frameDrawn); w->frameDrawn = true; }
            }
            return true;
        }
        case 0xA916: { // _HideWindow
            uint32_t wPtr = cpu_.pop32();
            if (auto* d = findDialogByPtr(wPtr)) d->visible = false;
            if (auto* w = findWindowByPtr(wPtr)) { w->visible = false; mem_.write8(w->ptr + 110, 0); redrawDesktopAndWindows(); }
            return true;
        }
        case 0xA919: { // _GetWTitle(win, VAR title)
            uint32_t tPtr = cpu_.pop32();
            uint32_t wPtr = cpu_.pop32();
            if (tPtr) {
                auto* w = findWindowByPtr(wPtr);
                mem_.writePString(tPtr, w ? w->title : "");
            }
            return true;
        }
        case 0xA91A: { // _SetWTitle(win, title)
            uint32_t tPtr = cpu_.pop32();
            uint32_t wPtr = cpu_.pop32();
            if (auto* w = findWindowByPtr(wPtr)) {
                w->title = mem_.readPString(tPtr);
                syncWindowRecordToRam(*w);
                if (w->visible) drawWindowChrome(*w, (w == frontWindow()), false);
            }
            return true;
        }
        case 0xA91B: { // _MoveWindow(win, hGlobal, vGlobal, front)
            bool front = (cpu_.pop16() & 0xFF00) != 0;
            int16_t vG = static_cast<int16_t>(cpu_.pop16());
            int16_t hG = static_cast<int16_t>(cpu_.pop16());
            uint32_t wPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (auto* w = findWindowByPtr(wPtr)) {
                int16_t ww = static_cast<int16_t>(w->contentRect.width());
                int16_t wh = static_cast<int16_t>(w->contentRect.height());
                w->contentRect = {vG, hG, static_cast<int16_t>(vG + wh), static_cast<int16_t>(hG + ww)};
                if (auto* d = findDialogByPtr(wPtr)) d->bounds = w->contentRect;
                MacRect pb = {static_cast<int16_t>(-vG), static_cast<int16_t>(-hG),
                              static_cast<int16_t>(static_cast<int>(mem_.screenHeight()) - vG),
                              static_cast<int16_t>(static_cast<int>(mem_.screenWidth()) - hG)};
                if ((mem_.read16(wPtr + 6) & 0xC000u) == 0xC000u) {
                    uint32_t pm = mem_.derefHandle(mem_.read32(wPtr + 2));
                    if (pm) mem_.writeRect(pm + 6, pb);
                } else {
                    mem_.writeRect(wPtr + 8, pb);
                }
                {
                    int16_t bp = static_cast<int16_t>(w->procID & 0x000Fu);
                    int16_t th = (w->procID >= 2048) ? 11 : ((bp == 1 || bp == 2 || bp == 3) ? 0 : 19);
                    MacRect strucR = {static_cast<int16_t>(w->contentRect.top - th), static_cast<int16_t>(w->contentRect.left - 1),
                                      static_cast<int16_t>(w->contentRect.bottom + 1), static_cast<int16_t>(w->contentRect.right + 1)};
                    if (uint32_t sr = mem_.read32(wPtr + 114)) setRegionRect(sr, strucR);
                    if (uint32_t cr = mem_.read32(wPtr + 118)) setRegionRect(cr, w->contentRect);
                    if (w->wdefHandle && !w->wdefFailed && wdefDepth_ == 0) {
                        callWindowDefProc(*w, 2 /*wCalcRgns*/, 0);
                    }
                }
                if (front) {
                    HLEWindow copy = *w;
                    windows_.erase(std::remove_if(windows_.begin(), windows_.end(),
                                                  [wPtr](const HLEWindow& x) { return x.ptr == wPtr; }),
                                   windows_.end());
                    windows_.push_back(copy);
                }
                if (w->visible) {
                    redrawDesktopAndWindows();
                    if (findDialogByPtr(wPtr)) drawDialog(wPtr);
                }
            }
            return true;
        }
        case 0xA91D: { // _SizeWindow(win, w, h, fUpdate)
            bool fUpdate = (cpu_.pop16() & 0xFF00u) != 0;
            int16_t nh = static_cast<int16_t>(cpu_.pop16());
            int16_t nw = static_cast<int16_t>(cpu_.pop16());
            uint32_t wPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (nw == 0 && nh == 0) return true; // Inside Macintosh: (0,0) is a no-op
            nw = std::max<int16_t>(1, nw);
            nh = std::max<int16_t>(1, nh);
            if (auto* w = findWindowByPtr(wPtr)) {
                uint32_t wp = w->ptr;
                bool prevNeedsUpdate = w->needsUpdate;
                w->contentRect.right = static_cast<int16_t>(w->contentRect.left + nw);
                w->contentRect.bottom = static_cast<int16_t>(w->contentRect.top + nh);

                // Preserve local origin of portRect while updating its dimensions
                MacRect oldPortRect = mem_.readRect(wp + 16);
                MacRect newPortRect = {
                    oldPortRect.top,
                    oldPortRect.left,
                    static_cast<int16_t>(oldPortRect.top + nh),
                    static_cast<int16_t>(oldPortRect.left + nw)
                };
                mem_.writeRect(wp + 16, newPortRect);
                if (uint32_t vr = mem_.read32(wp + 24)) setRegionRect(vr, newPortRect);

                // Sync CGrafPort PixMap bounds or classic GrafPort portBits bounds
                MacRect portBounds = {
                    static_cast<int16_t>(oldPortRect.top - w->contentRect.top),
                    static_cast<int16_t>(oldPortRect.left - w->contentRect.left),
                    static_cast<int16_t>(oldPortRect.top + static_cast<int>(mem_.screenHeight()) - w->contentRect.top),
                    static_cast<int16_t>(oldPortRect.left + static_cast<int>(mem_.screenWidth()) - w->contentRect.left)
                };
                if ((mem_.read16(wp + 6) & 0xC000u) == 0xC000u) {
                    uint32_t pm = mem_.derefHandle(mem_.read32(wp + 2));
                    if (pm) mem_.writeRect(pm + 6, portBounds);
                } else {
                    mem_.writeRect(wp + 8, portBounds);
                }

                // Update WindowRecord strucRgn (+114), contRgn (+118), updateRgn (+122)
                int16_t bp = static_cast<int16_t>(w->procID & 0x000Fu);
                int16_t th = (w->procID >= 2048 || w->procID == 544) ? 11 : ((bp == 1 || bp == 2 || bp == 3) ? 0 : 19);
                MacRect strucR = {
                    static_cast<int16_t>(w->contentRect.top - th),
                    static_cast<int16_t>(w->contentRect.left - 1),
                    static_cast<int16_t>(w->contentRect.bottom + 1),
                    static_cast<int16_t>(w->contentRect.right + 1)
                };
                if (uint32_t sr = mem_.read32(wp + 114)) setRegionRect(sr, strucR);
                if (uint32_t cr = mem_.read32(wp + 118)) setRegionRect(cr, w->contentRect);
                if (w->wdefHandle && !w->wdefFailed && wdefDepth_ == 0) {
                    callWindowDefProc(*w, 2 /*wCalcRgns*/, 0);
                }
                if (fUpdate) {
                    if (uint32_t ur = mem_.read32(wp + 122)) setRegionRect(ur, w->contentRect);
                }

                if (auto* d = findDialogByPtr(wp)) d->bounds = w->contentRect;
                if (w->visible) redrawDesktopAndWindows();

                // Re-lookup in case vector untouched, and honor fUpdate for updateEvt queueing
                if (auto* w2 = findWindowByPtr(wp)) {
                    w2->needsUpdate = fUpdate ? true : prevNeedsUpdate;
                }
                if ((currentPort_ & 0x00FFFFFFu) == wp) {
                    syncQuickDrawFromPort(currentPort_);
                }
            }
            return true;
        }
        case 0xA92B: { // _GrowWindow(win, startPt, bBox) -> long
            auto drawGrowOutline = [&](const MacRect& contentR, int16_t titleH) {
                if (auto* gw = findWindowByPtr(growTrack_.windowPtr);
                    gw && gw->wdefHandle && !gw->wdefFailed && wdefDepth_ == 0) {
                    uint32_t tmpRect = mem_.newPtr(8, true);
                    if (tmpRect) {
                        mem_.writeRect(tmpRect, contentR);
                        bool ok = false;
                        callWindowDefProc(*gw, 5 /*wGrow*/, tmpRect, &ok);
                        mem_.disposePtr(tmpRect);
                        if (ok) return;
                    }
                }
                PortSurface savedSurf = qd_.targetSurface();
                qd_.clearTargetSurface();
                GrafState saved = qd_.state();
                qd_.resetClip();
                qd_.setOrigin(0, 0);
                qd_.penNormal();
                qd_.state().penMode = patXor;
                qd_.state().penPat = QuickDraw::PAT_GRAY;
                MacRect outer = {
                    static_cast<int16_t>(contentR.top - titleH),
                    contentR.left,
                    contentR.bottom,
                    contentR.right
                };
                qd_.frameRect(outer);
                if (titleH > 0 && contentR.width() > 2) {
                    qd_.paintRect({static_cast<int16_t>(contentR.top - 1),
                                   static_cast<int16_t>(contentR.left + 1),
                                   contentR.top,
                                   static_cast<int16_t>(contentR.right - 1)});
                }
                if (contentR.width() > 32 && contentR.height() > 32) {
                    int16_t vx = static_cast<int16_t>(contentR.right - 16);
                    int16_t hy = static_cast<int16_t>(contentR.bottom - 16);
                    qd_.paintRect({contentR.top, vx,
                                   static_cast<int16_t>(contentR.bottom - 1),
                                   static_cast<int16_t>(vx + 1)});
                    qd_.paintRect({hy, static_cast<int16_t>(contentR.left + 1),
                                   static_cast<int16_t>(hy + 1), vx});
                    qd_.paintRect({hy, static_cast<int16_t>(vx + 1),
                                   static_cast<int16_t>(hy + 1),
                                   static_cast<int16_t>(contentR.right - 1)});
                }
                qd_.state() = saved;
                qd_.setTargetSurface(savedSurf);
            };

            if (!growTrack_.active) {
                uint32_t bBoxPtr = mem_.read32(cpu_.a[7] + 0) & 0x00FFFFFFu;
                uint32_t startPt = mem_.read32(cpu_.a[7] + 4);
                uint32_t wPtr    = mem_.read32(cpu_.a[7] + 8) & 0x00FFFFFFu;
                HLEWindow* w = findWindowByPtr(wPtr);
                if (!w) {
                    cpu_.pop32(); cpu_.pop32(); cpu_.pop32();
                    mem_.write32(cpu_.a[7], 0);
                    return true;
                }
                int16_t sv = static_cast<int16_t>((startPt >> 16) & 0xFFFF);
                int16_t sh = static_cast<int16_t>(startPt & 0xFFFF);
                int scrW = static_cast<int>(mem_.screenWidth());
                int scrH = static_cast<int>(mem_.screenHeight());
                int minW = 64;
                int minH = 64;
                int screenMaxW = std::max(minW, scrW - static_cast<int>(w->contentRect.left));
                int screenMaxH = std::max(minH, scrH - static_cast<int>(w->contentRect.top));
                int maxW = screenMaxW;
                int maxH = screenMaxH;
                if (bBoxPtr != 0 && bBoxPtr + 8u <= RAM_SIZE) {
                    MacRect bb = mem_.readRect(bBoxPtr);
                    if (bb.left > 0) minW = std::max<int>(16, bb.left);
                    if (bb.top > 0)  minH = std::max<int>(16, bb.top);
                    screenMaxW = std::max(minW, scrW - static_cast<int>(w->contentRect.left));
                    screenMaxH = std::max(minH, scrH - static_cast<int>(w->contentRect.top));
                    maxW = (bb.right > 0)  ? std::min<int>(bb.right, screenMaxW)  : screenMaxW;
                    maxH = (bb.bottom > 0) ? std::min<int>(bb.bottom, screenMaxH) : screenMaxH;
                    if (maxW < minW) maxW = minW;
                    if (maxH < minH) maxH = minH;
                }
                int16_t bp = static_cast<int16_t>(w->procID & 0x000Fu);
                int16_t th = (w->procID >= 2048 || w->procID == 544) ? 11 : ((bp == 1 || bp == 2 || bp == 3) ? 0 : 19);

                growTrack_ = {};
                growTrack_.active = true;
                growTrack_.windowPtr = w->ptr;
                growTrack_.origRect = w->contentRect;
                growTrack_.startPt = {sv, sh};
                growTrack_.titleH = th;
                growTrack_.minW = static_cast<int16_t>(minW);
                growTrack_.minH = static_cast<int16_t>(minH);
                growTrack_.maxW = static_cast<int16_t>(maxW);
                growTrack_.maxH = static_cast<int16_t>(maxH);
                growTrack_.curW = static_cast<int16_t>(w->contentRect.width());
                growTrack_.curH = static_cast<int16_t>(w->contentRect.height());
                growTrack_.outlineDrawn = false;
            }

            // Consume queued mouseUp/nullEvent while tracking resize drag
            bool done = !mouseBtnDown_;
            while (!events_.empty()) {
                MacEvent ev = events_.front();
                if (ev.what == MacEventWhat::mouseUp) {
                    events_.pop_front();
                    mousePos_ = ev.where;
                    mouseBtnDown_ = false;
                    done = true;
                    break;
                } else if (ev.what == MacEventWhat::nullEvent) {
                    events_.pop_front();
                } else {
                    break;
                }
            }

            int rawW = static_cast<int>(growTrack_.origRect.width()) +
                       (static_cast<int>(mousePos_.h) - static_cast<int>(growTrack_.startPt.h));
            int rawH = static_cast<int>(growTrack_.origRect.height()) +
                       (static_cast<int>(mousePos_.v) - static_cast<int>(growTrack_.startPt.v));
            int16_t newW = static_cast<int16_t>(std::clamp(rawW, static_cast<int>(growTrack_.minW), static_cast<int>(growTrack_.maxW)));
            int16_t newH = static_cast<int16_t>(std::clamp(rawH, static_cast<int>(growTrack_.minH), static_cast<int>(growTrack_.maxH)));
            MacRect previewR = {
                growTrack_.origRect.top,
                growTrack_.origRect.left,
                static_cast<int16_t>(growTrack_.origRect.top + newH),
                static_cast<int16_t>(growTrack_.origRect.left + newW)
            };

            if (!done) {
                if (!growTrack_.outlineDrawn ||
                    previewR.right != growTrack_.drawnRect.right ||
                    previewR.bottom != growTrack_.drawnRect.bottom) {
                    if (growTrack_.outlineDrawn) {
                        drawGrowOutline(growTrack_.drawnRect, growTrack_.titleH);
                    }
                    drawGrowOutline(previewR, growTrack_.titleH);
                    growTrack_.outlineDrawn = true;
                    growTrack_.drawnRect = previewR;
                }
                growTrack_.curW = newW;
                growTrack_.curH = newH;
                cpu_.pc = (cpu_.pc - 2) & 0x00FFFFFFu;
                idleYieldFrame_ = true;
                cpu_.requestYield();
                return true;
            }

            // Mouse released: erase XOR outline cleanly before returning!
            if (growTrack_.outlineDrawn) {
                drawGrowOutline(growTrack_.drawnRect, growTrack_.titleH);
                growTrack_.outlineDrawn = false;
            }

            int16_t origW = static_cast<int16_t>(growTrack_.origRect.width());
            int16_t origH = static_cast<int16_t>(growTrack_.origRect.height());
            bool moved = (mousePos_.h != growTrack_.startPt.h || mousePos_.v != growTrack_.startPt.v);
            growTrack_.active = false;

            cpu_.pop32(); // bBox
            cpu_.pop32(); // startPt
            cpu_.pop32(); // win
            uint32_t result = 0;
            if (moved && (newW != origW || newH != origH)) {
                result = (static_cast<uint32_t>(static_cast<uint16_t>(newH)) << 16) |
                         static_cast<uint16_t>(newW);
            }
            mem_.write32(cpu_.a[7], result);
            return true;
        }
        case 0xA91F: // _SelectWindow
        case 0xA920: { // _BringToFront
            uint32_t wPtr = cpu_.pop32() & 0x00FFFFFFu;
            for (size_t i = 0; i < windows_.size(); ++i) {
                if (windows_[i].ptr == wPtr) {
                    HLEWindow w = windows_[i];
                    windows_.erase(windows_.begin() + static_cast<ptrdiff_t>(i));
                    windows_.push_back(w);
                    redrawDesktopAndWindows();
                    break;
                }
            }
            return true;
        }
        case 0xA924: { // _FrontWindow() -> WindowPtr
            HLEWindow* fw = frontWindow();
            mem_.write32(cpu_.a[7], fw ? fw->ptr : 0);
            return true;
        }
        case 0xA92C: { // _FindWindow(pt, VAR whichWindow) -> int16
            uint32_t outWinPtr = cpu_.pop32();
            uint32_t ptVal = cpu_.pop32();
            int16_t v = static_cast<int16_t>((ptVal >> 16) & 0xFFFF);
            int16_t h = static_cast<int16_t>(ptVal & 0xFFFF);

            int16_t part = inDesk;
            uint32_t hitWin = 0;
            int16_t mbarH = static_cast<int16_t>(mem_.read16(lm::MBarHeight));

            if (mbarH > 0 && v < mbarH) {
                part = inMenuBar;
            } else {
                for (auto it = windows_.rbegin(); it != windows_.rend(); ++it) {
                    if (!it->visible) continue;
                    // Execute custom 68k WDEF wHit(1) if attached, falling back safely to built-in hit-testing!
                    if (it->wdefHandle && !it->wdefFailed && wdefDepth_ == 0) {
                        bool ok = false;
                        int32_t wHitRes = callWindowDefProc(*it, 1 /*wHit*/, ptVal, &ok);
                        if (ok) {
                            if (wHitRes == 0) continue; // wNoHit -> test windows behind
                            hitWin = it->ptr;
                            switch (wHitRes) {
                                case 1: part = inContent; break;
                                case 2: part = inDrag; break;
                                case 3: part = inGrow; break;
                                case 4: part = inGoAway; break;
                                case 5: part = inZoomIn; break;
                                case 6: part = inZoomOut; break;
                                default: part = inContent; break;
                            }
                            break;
                        }
                    }
                    int16_t baseProc = static_cast<int16_t>(it->procID & 0x000Fu);
                    bool hasTitleBar = (it->procID >= 2048 || it->procID == 544) || !(baseProc == 1 || baseProc == 2 || baseProc == 3);
                    if (hasTitleBar) {
                        int16_t titleH = (it->procID >= 2048 || it->procID == 544) ? 11 : 19;
                        MacRect titleBar = {
                            static_cast<int16_t>(it->contentRect.top - titleH),
                            it->contentRect.left,
                            it->contentRect.top,
                            it->contentRect.right
                        };
                        MacRect closeBox = {
                            static_cast<int16_t>(titleBar.top + 4),
                            static_cast<int16_t>(titleBar.left + 8),
                            static_cast<int16_t>(titleBar.top + 15),
                            static_cast<int16_t>(titleBar.left + 19)
                        };
                        if (it->hasGoAway && closeBox.contains(h, v)) {
                            part = inGoAway;
                            hitWin = it->ptr;
                            break;
                        }
                        if (titleBar.contains(h, v)) {
                            part = inDrag;
                            hitWin = it->ptr;
                            break;
                        }
                    }
                    bool hasGrowBox = (it->procID == 0 || it->procID == 8);
                    if (hasGrowBox) {
                        int16_t growLeft = std::max<int16_t>(it->contentRect.left,
                                                             static_cast<int16_t>(it->contentRect.right - 16));
                        int16_t growTop  = std::max<int16_t>(it->contentRect.top,
                                                             static_cast<int16_t>(it->contentRect.bottom - 16));
                        if (h >= growLeft && h <= it->contentRect.right &&
                            v >= growTop && v <= it->contentRect.bottom) {
                            part = inGrow;
                            hitWin = it->ptr;
                            break;
                        }
                    }
                    if (it->contentRect.contains(h, v)) {
                        part = inContent;
                        hitWin = it->ptr;
                        break;
                    }
                }
            }
            if (outWinPtr) mem_.write32(outWinPtr, hitWin);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(part));
            return true;
        }
        case 0xA91E: { // _TrackGoAway(win, pt) -> Boolean
            /*uint32_t ptVal =*/ cpu_.pop32();
            /*uint32_t wPtr =*/ cpu_.pop32();
            mem_.write16(cpu_.a[7], 0x0100); // True!
            return true;
        }
        case 0xA83B: { // _TrackBox(theWindow, thePt, partCode) -> Boolean
            cpu_.pop16(); cpu_.pop32(); cpu_.pop32();
            mem_.write16(cpu_.a[7], 0x0000);
            return true;
        }
        case 0xA83A: { // _ZoomWindow(theWindow, partCode, front)
            cpu_.pop16(); cpu_.pop16(); cpu_.pop32();
            return true;
        }
        case 0xA925: { // _DragWindow(win, startPt, boundsRect) — live dotted gray XOR drop outline!
            auto drawDragOutline = [&](const MacRect& contentR, int16_t titleH) {
                PortSurface savedSurf = qd_.targetSurface();
                qd_.clearTargetSurface();
                GrafState saved = qd_.state();
                qd_.resetClip();
                qd_.setOrigin(0, 0);
                qd_.penNormal();
                qd_.state().penMode = patXor;
                qd_.state().penPat = QuickDraw::PAT_GRAY;
                MacRect outer = {
                    static_cast<int16_t>(contentR.top - titleH),
                    contentR.left,
                    contentR.bottom,
                    contentR.right
                };
                qd_.frameRect(outer);
                if (titleH > 0 && contentR.width() > 2) {
                    qd_.paintRect({static_cast<int16_t>(contentR.top - 1),
                                   static_cast<int16_t>(contentR.left + 1),
                                   contentR.top,
                                   static_cast<int16_t>(contentR.right - 1)});
                }
                qd_.state() = saved;
                qd_.setTargetSurface(savedSurf);
                mem_.markDisplayDirty();
            };

            if (!dragTrack_.active) {
                uint32_t boundsPtr = mem_.read32(cpu_.a[7] + 0) & 0x00FFFFFFu;
                uint32_t startPt   = mem_.read32(cpu_.a[7] + 4);
                uint32_t wPtr      = mem_.read32(cpu_.a[7] + 8) & 0x00FFFFFFu;
                HLEWindow* w = findWindowByPtr(wPtr);
                if (!w) {
                    cpu_.pop32(); cpu_.pop32(); cpu_.pop32();
                    return true;
                }
                int16_t sv = static_cast<int16_t>((startPt >> 16) & 0xFFFF);
                int16_t sh = static_cast<int16_t>(startPt & 0xFFFF);
                int16_t mbarH = static_cast<int16_t>(mem_.read16(lm::MBarHeight));
                MacRect lim = {mbarH, 0, static_cast<int16_t>(mem_.screenHeight()), static_cast<int16_t>(mem_.screenWidth())};
                if (boundsPtr != 0 && boundsPtr + 8u <= RAM_SIZE) {
                    MacRect br = mem_.readRect(boundsPtr);
                    if (!br.empty()) lim = br;
                }
                int16_t bp = static_cast<int16_t>(w->procID & 0x000Fu);
                int16_t th = (w->procID >= 2048 || w->procID == 544) ? 11 : ((bp == 1 || bp == 2 || bp == 3) ? 0 : 19);

                dragTrack_ = {};
                dragTrack_.active = true;
                dragTrack_.windowPtr = w->ptr;
                dragTrack_.origRect = w->contentRect;
                dragTrack_.limitRect = lim;
                dragTrack_.startPt = {sv, sh};
                dragTrack_.titleH = th;
                dragTrack_.outlineDrawn = false;
            }

            bool done = !mouseBtnDown_;
            while (!events_.empty()) {
                MacEvent ev = events_.front();
                if (ev.what == MacEventWhat::mouseUp) {
                    events_.pop_front();
                    mousePos_ = ev.where;
                    mouseBtnDown_ = false;
                    done = true;
                    break;
                } else if (ev.what == MacEventWhat::nullEvent) {
                    events_.pop_front();
                } else {
                    break;
                }
            }

            int16_t curH = mousePos_.h;
            int16_t curV = mousePos_.v;
            if (!dragTrack_.limitRect.empty()) {
                curH = std::clamp<int16_t>(curH, dragTrack_.limitRect.left,
                                           static_cast<int16_t>(dragTrack_.limitRect.right - 1));
                curV = std::clamp<int16_t>(curV, dragTrack_.limitRect.top,
                                           static_cast<int16_t>(dragTrack_.limitRect.bottom - 1));
            }
            int16_t dh = static_cast<int16_t>(curH - dragTrack_.startPt.h);
            int16_t dv = static_cast<int16_t>(curV - dragTrack_.startPt.v);
            int16_t mbarH = static_cast<int16_t>(mem_.read16(lm::MBarHeight));
            int16_t minTop = static_cast<int16_t>(std::max<int16_t>(20, mbarH) + dragTrack_.titleH);
            int16_t origW = static_cast<int16_t>(dragTrack_.origRect.width());
            int16_t origH = static_cast<int16_t>(dragTrack_.origRect.height());
            int16_t newL = static_cast<int16_t>(dragTrack_.origRect.left + dh);
            int16_t newT = std::max<int16_t>(minTop, static_cast<int16_t>(dragTrack_.origRect.top + dv));
            MacRect previewR = {newT, newL, static_cast<int16_t>(newT + origH), static_cast<int16_t>(newL + origW)};

            if (!done) {
                if (!dragTrack_.outlineDrawn ||
                    previewR.left != dragTrack_.drawnRect.left ||
                    previewR.top != dragTrack_.drawnRect.top) {
                    if (dragTrack_.outlineDrawn) {
                        drawDragOutline(dragTrack_.drawnRect, dragTrack_.titleH);
                    }
                    drawDragOutline(previewR, dragTrack_.titleH);
                    dragTrack_.outlineDrawn = true;
                    dragTrack_.drawnRect = previewR;
                }
                cpu_.pc = (cpu_.pc - 2) & 0x00FFFFFFu;
                idleYieldFrame_ = true;
                cpu_.requestYield();
                return true;
            }

            if (dragTrack_.outlineDrawn) {
                drawDragOutline(dragTrack_.drawnRect, dragTrack_.titleH);
                dragTrack_.outlineDrawn = false;
            }

            uint32_t wPtr = dragTrack_.windowPtr;
            int16_t th = dragTrack_.titleH;
            MacRect origR = dragTrack_.origRect;
            dragTrack_.active = false;

            cpu_.pop32(); // boundsRect
            cpu_.pop32(); // startPt
            cpu_.pop32(); // win

            if (auto* w = findWindowByPtr(wPtr)) {
                bool moved = (previewR.left != origR.left || previewR.top != origR.top);
                bool bringFront = ((curModifiers_ & 0x0100u) == 0) && (w != frontWindow());
                if (moved) {
                    w->contentRect = previewR;
                    if (auto* d = findDialogByPtr(wPtr)) d->bounds = w->contentRect;
                    MacRect pr = mem_.readRect(wPtr + 16);
                    MacRect portBounds = {
                        static_cast<int16_t>(pr.top - w->contentRect.top),
                        static_cast<int16_t>(pr.left - w->contentRect.left),
                        static_cast<int16_t>(pr.top + static_cast<int>(mem_.screenHeight()) - w->contentRect.top),
                        static_cast<int16_t>(pr.left + static_cast<int>(mem_.screenWidth()) - w->contentRect.left)
                    };
                    if ((mem_.read16(wPtr + 6) & 0xC000u) == 0xC000u) {
                        uint32_t pm = mem_.derefHandle(mem_.read32(wPtr + 2));
                        if (pm) mem_.writeRect(pm + 6, portBounds);
                    } else {
                        mem_.writeRect(wPtr + 8, portBounds);
                    }
                    MacRect strucR = {static_cast<int16_t>(w->contentRect.top - th),
                                      static_cast<int16_t>(w->contentRect.left - 1),
                                      static_cast<int16_t>(w->contentRect.bottom + 1),
                                      static_cast<int16_t>(w->contentRect.right + 1)};
                    if (uint32_t sr = mem_.read32(wPtr + 114)) setRegionRect(sr, strucR);
                    if (uint32_t cr = mem_.read32(wPtr + 118)) setRegionRect(cr, w->contentRect);
                    if (w->wdefHandle && !w->wdefFailed && wdefDepth_ == 0) {
                        callWindowDefProc(*w, 2 /*wCalcRgns*/, 0);
                    }
                }
                if (bringFront) {
                    HLEWindow copy = *w;
                    windows_.erase(std::remove_if(windows_.begin(), windows_.end(),
                                                  [wPtr](const HLEWindow& x) { return x.ptr == wPtr; }),
                                   windows_.end());
                    windows_.push_back(copy);
                }
                if (moved || bringFront) {
                    redrawDesktopAndWindows();
                    if (findDialogByPtr(wPtr)) drawDialog(wPtr);
                    if ((currentPort_ & 0x00FFFFFFu) == wPtr) {
                        syncQuickDrawFromPort(currentPort_);
                    }
                }
            }
            return true;
        }
        case 0xA922: { // _BeginUpdate(win) — NEVER wipe content white!
            uint32_t wPtr = cpu_.pop32();
            if (auto* w = findWindowByPtr(wPtr)) {
                w->needsUpdate = false;
                if (w->visible && !findDialogByPtr(wPtr)) {
                    drawWindowChrome(*w, (w == frontWindow()), false);
                    w->frameDrawn = true;
                }
            }
            return true;
        }
        case 0xA923: { // _EndUpdate(win)
            cpu_.pop32();
            drawAppChrome();
            return true;
        }
        case 0xA928: { // _InvalRect(r)
            cpu_.pop32();
            if (auto* w = findWindowByPtr(currentPort_)) w->needsUpdate = true;
            return true;
        }
        case 0xA92A: { // _ValidRect(r)
            cpu_.pop32();
            return true;
        }
        case 0xA904: { // _DrawGrowIcon(win)
            uint32_t wPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (auto* w = findWindowByPtr(wPtr)) {
                drawGrowIcon(*w, w == frontWindow());
            }
            return true;
        }
        case 0xA91C: { // _HiliteWindow(win, fHilite)
            cpu_.pop16();
            cpu_.pop32();
            return true;
        }
        case 0xA910: { // _GetWMgrPort(VAR wPort)
            uint32_t p = cpu_.pop32();
            if (p) mem_.write32(p, screenPort_);
            return true;
        }
        case 0xA909: { cpu_.pop32(); return true; } // _CalcVis(window)
        case 0xA90A: // _CalcVBehind(startWindow, clobberedRgn)
        case 0xA90C: // _PaintOne(window, clobberedRgn)
        case 0xA90D: { cpu_.pop32(); cpu_.pop32(); return true; } // _PaintBehind(startWindow, clobberedRgn)
        case 0xA9B7: { cpu_.pop16(); return true; } // _CloseDeskAcc(refNum)
    }
    return false;
}

bool Toolbox::isAppleMenu(const HLEMenu& m) const {
    return (!m.title.empty() && static_cast<uint8_t>(m.title[0]) == 0x14u) ||
           (m.title == "Apple") || (m.menuID == 128 && m.inMenuBar);
}

HLEMenu Toolbox::effectiveMenuForDisplay(const HLEMenu& m) const {
    if (!immersiveMode_ || !isAppleMenu(m)) return m;
    HLEMenu eff = m;
    if (!eff.items.empty() && !eff.items.back().isSeparator) {
        HLEMenuItem sep;
        sep.text = "-";
        sep.isSeparator = true;
        sep.enabled = false;
        eff.items.push_back(std::move(sep));
    }
    HLEMenuItem exitItem;
    exitItem.text = "Exit Immersive Mode";
    exitItem.enabled = true;
    eff.items.push_back(std::move(exitItem));
    return eff;
}

MacRect Toolbox::computeMenuRect(const HLEMenu& m, int left, int top, int minW) const {
    int mw = std::max(minW, BitmapFonts::stringWidth(FONT_CHICAGO, m.title) + 28);
    for (const auto& it : m.items) {
        int extra = 32;
        if (it.cmdKey == 0x1B) extra = 38;
        else if (it.cmdKey != 0) extra = 52;
        mw = std::max(mw, BitmapFonts::stringWidth(FONT_CHICAGO, it.text) + extra);
    }
    int mh = std::max(18, static_cast<int>(m.items.size()) * 16 + 2);
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    int clampedL = std::clamp(left, 2, std::max(2, sw - mw - 4));
    int clampedT = std::clamp(top, 20, std::max(20, sh - mh - 4));
    int clampedB = std::min(sh - 4, clampedT + mh);
    int clampedR = std::min(sw - 4, clampedL + mw);
    return {static_cast<int16_t>(clampedT), static_cast<int16_t>(clampedL),
            static_cast<int16_t>(clampedB), static_cast<int16_t>(clampedR)};
}

void Toolbox::saveMenuPixels(const MacRect& r, bool isSub) {
    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    MacRect sr = {
        static_cast<int16_t>(std::max<int>(0, r.top - 2)),
        static_cast<int16_t>(std::max<int>(0, r.left - 2)),
        static_cast<int16_t>(std::min<int>(sh, r.bottom + 4)),
        static_cast<int16_t>(std::min<int>(sw, r.right + 4))
    };
    MacRect& dstRect = isSub ? menuTrack_.savedSubRect : menuTrack_.savedRect;
    bool& hasSaved = isSub ? menuTrack_.hasSavedSubPixels : menuTrack_.hasSavedPixels;
    std::vector<uint8_t>& buf = isSub ? menuTrack_.savedSubVram : menuTrack_.savedVram;
    dstRect = sr;
    hasSaved = false;
    if (mem_.indexedColorMode() && !sr.empty()) {
        int w = sr.width(), h = sr.height();
        buf.resize(static_cast<size_t>(w * h));
        for (int y = 0; y < h; ++y) {
            mem_.readBytes(COLOR_VRAM_BASE + static_cast<uint32_t>((sr.top + y) * sw + sr.left),
                           buf.data() + static_cast<size_t>(y * w),
                           static_cast<uint32_t>(w));
        }
        hasSaved = true;
    }
}

void Toolbox::restoreMenuPixels(bool isSub) {
    MacRect& sr = isSub ? menuTrack_.savedSubRect : menuTrack_.savedRect;
    bool& hasSaved = isSub ? menuTrack_.hasSavedSubPixels : menuTrack_.hasSavedPixels;
    std::vector<uint8_t>& buf = isSub ? menuTrack_.savedSubVram : menuTrack_.savedVram;
    if (hasSaved && mem_.indexedColorMode()) {
        int sw = static_cast<int>(mem_.screenWidth());
        int w = sr.width(), h = sr.height();
        for (int y = 0; y < h; ++y) {
            mem_.writeBytes(COLOR_VRAM_BASE + static_cast<uint32_t>((sr.top + y) * sw + sr.left),
                            buf.data() + static_cast<size_t>(y * w),
                            static_cast<uint32_t>(w));
        }
        mem_.markDisplayDirty();
        hasSaved = false;
        buf.clear();
    } else {
        redrawDesktopAndWindows();
        if (isSub && menuTrack_.active && menuTrack_.menuIdx < menus_.size()) {
            HLEMenu eff = effectiveMenuForDisplay(menus_[menuTrack_.menuIdx]);
            drawStandardMenuBox(eff, menuTrack_.menuRect, menuTrack_.chosenItem);
        }
    }
}

void Toolbox::drawStandardMenuBox(const HLEMenu& m, const MacRect& mr, int16_t hiItem) {
    PortSurface savedSurf = qd_.targetSurface();
    qd_.clearTargetSurface();
    GrafState saved = qd_.state();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    qd_.setForeColor({0, 0, 0});
    qd_.setBackColor({255, 255, 255});
    bool usePlatinum = qd_.colorMode() && !mem_.indexedColorMode();

    // Classic drop shadow + crisp white menu frame
    qd_.fillRect({static_cast<int16_t>(mr.top + 2), mr.right,
                  static_cast<int16_t>(mr.bottom + 2), static_cast<int16_t>(mr.right + 2)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({mr.bottom, static_cast<int16_t>(mr.left + 2),
                  static_cast<int16_t>(mr.bottom + 2), static_cast<int16_t>(mr.right + 2)}, QuickDraw::PAT_BLACK);
    qd_.fillRect(mr, QuickDraw::PAT_WHITE);
    qd_.frameRect(mr);

    bool menuEnabled = (m.enableFlags & 1u) != 0;
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    int y = mr.top + 1;
    for (size_t i = 0; i < m.items.size() && y + 16 <= mr.bottom + 1; ++i) {
        const auto& it = m.items[i];
        MacRect ir = {static_cast<int16_t>(y), static_cast<int16_t>(mr.left + 1),
                      static_cast<int16_t>(y + 16), static_cast<int16_t>(mr.right - 1)};
        if (it.isSeparator) {
            qd_.fillRect({static_cast<int16_t>(y + 7), ir.left, static_cast<int16_t>(y + 8), ir.right},
                         QuickDraw::PAT_GRAY);
        } else {
            bool itemEnabled = menuEnabled && it.enabled;
            bool sel = (static_cast<int16_t>(i + 1) == hiItem && itemEnabled);
            qd_.state().txFace = it.style;
            if (sel) {
                qd_.fillRect(ir, QuickDraw::PAT_BLACK);
                qd_.setForeColor({0, 0, 0});
                qd_.state().txMode = srcBic;
            } else {
                qd_.state().txMode = srcOr;
                if (!itemEnabled && usePlatinum) qd_.setForeColor({132, 132, 144});
                else qd_.setForeColor({0, 0, 0});
            }

            // Mark char (skip when cmdKey == 0x1B since markChar stores submenu menuID!)
            if (it.cmdKey != 0x1B) {
                uint8_t mk = it.markChar ? it.markChar : (it.checked ? static_cast<uint8_t>(0x12) : 0u);
                if (mk != 0) {
                    std::string ms(1, static_cast<char>(mk));
                    qd_.drawStringAt(static_cast<int16_t>(ir.left + 4), static_cast<int16_t>(y + 12), ms);
                }
            }

            qd_.drawStringAt(static_cast<int16_t>(ir.left + 14), static_cast<int16_t>(y + 12), it.text);

            if (it.cmdKey == 0x1B) {
                // Draw crisp right-pointing submenu triangle
                int tx = ir.right - 10;
                int ty = y + 8;
                qd_.state().penMode = sel ? patBic : patCopy;
                qd_.state().penPat = QuickDraw::PAT_BLACK;
                for (int col = 0; col < 5; ++col) {
                    int half = 4 - col;
                    qd_.moveTo(static_cast<int16_t>(tx + col), static_cast<int16_t>(ty - half));
                    qd_.lineTo(static_cast<int16_t>(tx + col), static_cast<int16_t>(ty + half));
                }
                qd_.state().penMode = patCopy;
            } else if (it.cmdKey != 0) {
                std::string ks = std::string(1, static_cast<char>(0x11)) + std::string(1, it.cmdKey);
                int kw = BitmapFonts::stringWidth(FONT_CHICAGO, ks);
                qd_.drawStringAt(static_cast<int16_t>(ir.right - kw - 6), static_cast<int16_t>(y + 12), ks);
            }

            // Authentic Mac 50% stipple gray for disabled items in 1-bit / 8-bit indexed mode
            if (!itemEnabled && !usePlatinum) {
                qd_.state().penMode = patBic;
                qd_.state().penPat = QuickDraw::PAT_GRAY;
                qd_.paintRect(ir);
                qd_.state().penMode = patCopy;
                qd_.state().penPat = QuickDraw::PAT_BLACK;
            }

            qd_.setForeColor({0, 0, 0});
            qd_.state().txMode = srcOr;
            qd_.state().txFace = STYLE_PLAIN;
        }
        y += 16;
    }
    qd_.state() = saved;
    qd_.setTargetSurface(savedSurf);
    mem_.markDisplayDirty();
}

bool Toolbox::handleMenuTrap(uint16_t op) {
    auto parseMenuItemSpec = [](const std::string& rawSpec) -> HLEMenuItem {
        HLEMenuItem it;
        std::string s = rawSpec;
        if (!s.empty() && s[0] == '(') {
            it.enabled = false;
            s.erase(0, 1);
        }
        std::string clean;
        clean.reserve(s.size());
        for (size_t k = 0; k < s.size(); ++k) {
            char c = s[k];
            if (c == '/' && k + 1 < s.size()) {
                it.cmdKey = s[++k];
            } else if (c == '!' && k + 1 < s.size()) {
                it.markChar = static_cast<uint8_t>(s[++k]);
                if (it.cmdKey != 0x1B) it.checked = (it.markChar != 0);
            } else if (c == '<' && k + 1 < s.size()) {
                char st = s[++k];
                if (st == 'B' || st == 'b') it.style |= STYLE_BOLD;
                else if (st == 'I' || st == 'i') it.style |= STYLE_ITALIC;
                else if (st == 'U' || st == 'u') it.style |= STYLE_UNDERLINE;
                else if (st == 'O' || st == 'o') it.style |= STYLE_OUTLINE;
            } else if (c == '^' && k + 1 < s.size()) {
                ++k; // Icon number metachar
            } else {
                clean.push_back(c);
            }
        }
        if (it.cmdKey == 0x1B) it.checked = false;
        it.isSeparator = (!clean.empty() && clean[0] == '-');
        if (it.isSeparator) it.enabled = false;
        it.text = std::move(clean);
        return it;
    };

    auto syncMenuEnableFlagsToRam = [&](HLEMenu& m) {
        if (!m.handle) return;
        uint32_t mp = mem_.derefHandle(m.handle);
        if (mp && mem_.getHandleSize(m.handle) >= 14) {
            mem_.write32(mp + 10, m.enableFlags);
        }
    };

    auto parseMenuResourceBytes = [&](const uint8_t* data, size_t len, HLEMenu& m) {
        if (!data || len < 15) return;
        m.menuID = static_cast<int16_t>((static_cast<uint16_t>(data[0]) << 8) | data[1]);
        m.enableFlags = (static_cast<uint32_t>(data[10]) << 24) |
                        (static_cast<uint32_t>(data[11]) << 16) |
                        (static_cast<uint32_t>(data[12]) << 8) |
                         static_cast<uint32_t>(data[13]);
        uint8_t tlen = data[14];
        if (15u + tlen <= len) {
            m.title.assign(reinterpret_cast<const char*>(&data[15]), tlen);
        }
        size_t pos = 15u + tlen;
        size_t itemNum = 1;
        while (pos < len) {
            uint8_t ilen = data[pos++];
            if (ilen == 0 || pos + ilen + 4 > len) break;
            HLEMenuItem it;
            it.text.assign(reinterpret_cast<const char*>(&data[pos]), ilen);
            it.isSeparator = (!it.text.empty() && it.text[0] == '-');
            pos += ilen;
            // +0 = iconNum, +1 = cmdKey, +2 = markChar, +3 = style
            it.cmdKey   = static_cast<char>(data[pos + 1]);
            it.markChar = data[pos + 2];
            it.style    = data[pos + 3];
            it.checked  = (it.cmdKey != 0x1B && it.markChar != 0);
            bool flagEn = (itemNum <= 31) ? ((m.enableFlags & (1u << itemNum)) != 0) : true;
            it.enabled  = !it.isSeparator && flagEn;
            pos += 4;
            m.items.push_back(std::move(it));
            ++itemNum;
        }
    };

    auto findMenuIndexByID = [&](int16_t mid) -> int {
        for (size_t i = 0; i < menus_.size(); ++i) {
            if (menus_[i].menuID == mid) return static_cast<int>(i);
        }
        return -1;
    };

    auto trackStandardMenuLoop = [&](bool isPopUp) -> bool {
        // Consume queued mouse events during active menu / popup tracking
        bool done = !mouseBtnDown_;
        while (!events_.empty()) {
            MacEvent ev = events_.front();
            if (ev.what == MacEventWhat::mouseUp) {
                events_.pop_front();
                mousePos_ = ev.where;
                mouseBtnDown_ = false;
                done = true;
                break;
            } else if (ev.what == MacEventWhat::nullEvent) {
                events_.pop_front();
            } else {
                break;
            }
        }

        if (menuTrack_.mdefProc && menuTrack_.rectRamAddr) {
            uint32_t curPt = (static_cast<uint32_t>(static_cast<uint16_t>(mousePos_.v)) << 16) |
                             static_cast<uint16_t>(mousePos_.h);
            if (callMenuDefProc(menuTrack_.mdefProc, 1 /*mChooseMsg*/, menuTrack_.menuHandle,
                                menuTrack_.rectRamAddr, curPt, menuTrack_.itemRamAddr)) {
                menuTrack_.chosenItem = static_cast<int16_t>(mem_.read16(menuTrack_.itemRamAddr));
            } else {
                // Custom MDEF faulted during tracking -> cleanly fall back to built-in standard menu!
                menuTrack_.mdefProc = 0;
                if (menuTrack_.menuIdx < menus_.size()) {
                    drawStandardMenuBox(effectiveMenuForDisplay(menus_[menuTrack_.menuIdx]), menuTrack_.menuRect, 0);
                }
            }
        } else if (menuTrack_.menuIdx < menus_.size()) {
            const HLEMenu m = effectiveMenuForDisplay(menus_[menuTrack_.menuIdx]);
            bool menuEnabled = (m.enableFlags & 1u) != 0;

            // Check submenu hit first if a hierarchical submenu is currently open!
            if (menuTrack_.subActive && menuTrack_.subMenuIdx < menus_.size() &&
                menuTrack_.subMenuRect.contains(mousePos_.h, mousePos_.v)) {
                const HLEMenu& sm = menus_[menuTrack_.subMenuIdx];
                bool subEnabled = (sm.enableFlags & 1u) != 0;
                int16_t subHover = 0;
                int idx = (mousePos_.v - menuTrack_.subMenuRect.top - 1) / 16;
                if (subEnabled && idx >= 0 && idx < static_cast<int>(sm.items.size()) &&
                    !sm.items[static_cast<size_t>(idx)].isSeparator &&
                    sm.items[static_cast<size_t>(idx)].enabled) {
                    subHover = static_cast<int16_t>(idx + 1);
                }
                if (subHover != menuTrack_.subChosenItem) {
                    menuTrack_.subChosenItem = subHover;
                    drawStandardMenuBox(sm, menuTrack_.subMenuRect, subHover);
                }
            } else {
                int16_t hover = 0;
                if (menuEnabled && menuTrack_.menuRect.contains(mousePos_.h, mousePos_.v)) {
                    int idx = (mousePos_.v - menuTrack_.menuRect.top - 1) / 16;
                    if (idx >= 0 && idx < static_cast<int>(m.items.size()) &&
                        !m.items[static_cast<size_t>(idx)].isSeparator &&
                        m.items[static_cast<size_t>(idx)].enabled) {
                        hover = static_cast<int16_t>(idx + 1);
                    }
                }
                if (hover != menuTrack_.chosenItem) {
                    // Close old submenu if moving away from its parent item
                    if (menuTrack_.subActive) {
                        restoreMenuPixels(true);
                        menuTrack_.subActive = false;
                        menuTrack_.subChosenItem = 0;
                    }
                    menuTrack_.chosenItem = hover;
                    drawStandardMenuBox(m, menuTrack_.menuRect, hover);

                    // Open hierarchical submenu if hovering an hMenuCmd (0x1B) item!
                    if (hover >= 1 && hover <= static_cast<int16_t>(m.items.size())) {
                        const auto& hitItem = m.items[static_cast<size_t>(hover - 1)];
                        if (hitItem.cmdKey == 0x1B && hitItem.markChar != 0) {
                            int subIdx = findMenuIndexByID(static_cast<int16_t>(hitItem.markChar));
                            if (subIdx >= 0 && !menus_[static_cast<size_t>(subIdx)].items.empty()) {
                                const HLEMenu& sm = menus_[static_cast<size_t>(subIdx)];
                                int itemTop = menuTrack_.menuRect.top + 1 + (hover - 1) * 16;
                                int subL = menuTrack_.menuRect.right - 2;
                                MacRect smr = computeMenuRect(sm, subL, itemTop, 96);
                                if (smr.left < menuTrack_.menuRect.right - 4) {
                                    // Flip to left side of parent menu if right edge clipped
                                    int smW = smr.width();
                                    smr = computeMenuRect(sm, menuTrack_.menuRect.left - smW + 2, itemTop, 96);
                                }
                                menuTrack_.subActive = true;
                                menuTrack_.subMenuIdx = static_cast<size_t>(subIdx);
                                menuTrack_.subMenuID = sm.menuID;
                                menuTrack_.subChosenItem = 0;
                                menuTrack_.subMenuRect = smr;
                                saveMenuPixels(smr, true);
                                drawStandardMenuBox(sm, smr, 0);
                            }
                        }
                    }
                } else if (menuTrack_.subActive && menuTrack_.subChosenItem != 0 &&
                           !menuTrack_.subMenuRect.contains(mousePos_.h, mousePos_.v)) {
                    menuTrack_.subChosenItem = 0;
                    if (menuTrack_.subMenuIdx < menus_.size()) {
                        drawStandardMenuBox(menus_[menuTrack_.subMenuIdx], menuTrack_.subMenuRect, 0);
                    }
                }
            }
        }

        if (!done) {
            cpu_.pc = (cpu_.pc - 2) & 0x00FFFFFFu;
            idleYieldFrame_ = true;
            cpu_.requestYield();
            return true;
        }

        bool triggeredExitImmersive = (!isPopUp && menuTrack_.exitImmersiveItem > 0 &&
                                       menuTrack_.chosenItem == menuTrack_.exitImmersiveItem);
        uint32_t result = 0;
        if (triggeredExitImmersive) {
            result = 0; // Handled directly by ClassicMac host shell (never forwarded as app item!)
        } else if (menuTrack_.subActive && menuTrack_.subChosenItem > 0) {
            result = (static_cast<uint32_t>(static_cast<uint16_t>(menuTrack_.subMenuID)) << 16) |
                     static_cast<uint16_t>(menuTrack_.subChosenItem);
        } else if (menuTrack_.chosenItem > 0) {
            bool isSubParent = false;
            if (!menuTrack_.mdefProc && menuTrack_.menuIdx < menus_.size()) {
                const auto& m = menus_[menuTrack_.menuIdx];
                if (menuTrack_.chosenItem <= static_cast<int16_t>(m.items.size()) &&
                    m.items[static_cast<size_t>(menuTrack_.chosenItem - 1)].cmdKey == 0x1B) {
                    isSubParent = true;
                }
            }
            if (!isSubParent) {
                result = (static_cast<uint32_t>(static_cast<uint16_t>(menuTrack_.menuID)) << 16) |
                         static_cast<uint16_t>(menuTrack_.chosenItem);
            }
        }

        if (menuTrack_.rectRamAddr) {
            mem_.disposePtr(menuTrack_.rectRamAddr);
            menuTrack_.rectRamAddr = 0;
            menuTrack_.itemRamAddr = 0;
        }
        if (menuTrack_.subActive) {
            restoreMenuPixels(true);
            menuTrack_.subActive = false;
        }
        restoreMenuPixels(false);
        if (!isPopUp) {
            hilitedMenuID_ = 0;
            drawAppMenuBar();
        }
        menuTrack_.active = false;

        if (isPopUp) {
            cpu_.pop16(); // popUpItem
            cpu_.pop16(); // left
            cpu_.pop16(); // top
            cpu_.pop32(); // menuHandle
        } else {
            cpu_.pop32(); // startPt
        }
        mem_.write32(cpu_.a[7], result);
        if (triggeredExitImmersive && onExitImmersive) {
            onExitImmersive();
        }
        return true;
    };

    switch (op) {
        case 0xA930: // _InitMenus
        case 0xA934: // _ClearMenuBar
            menus_.clear();
            hilitedMenuID_ = 0;
            return true;
        case 0xA931: { // _NewMenu(menuID, menuTitle) -> MenuHandle
            uint32_t titlePtr = cpu_.pop32();
            int16_t menuID = static_cast<int16_t>(cpu_.pop16());
            uint32_t h = mem_.newHandle(16, true);
            uint32_t mp = mem_.derefHandle(h);
            if (mp) {
                mem_.write16(mp + 0, static_cast<uint16_t>(menuID));
                mem_.write32(mp + 10, 0xFFFFFFFFu); // enableFlags
            }
            HLEMenu m;
            m.handle = h;
            m.menuID = menuID;
            m.title = mem_.readPString(titlePtr);
            m.enableFlags = 0xFFFFFFFFu;
            menus_.push_back(m);
            mem_.write32(cpu_.a[7], h);
            return true;
        }
        case 0xA933: { // _AppendMenu(menu, data)
            uint32_t dataPtr = cpu_.pop32();
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            std::string data = mem_.readPString(dataPtr);
            for (auto& m : menus_) {
                if (m.handle == h) {
                    size_t pos = 0;
                    while (pos < data.size()) {
                        size_t sep = data.find(';', pos);
                        if (sep == std::string::npos) sep = data.size();
                        std::string itemStr = data.substr(pos, sep - pos);
                        if (!itemStr.empty()) {
                            HLEMenuItem it = parseMenuItemSpec(itemStr);
                            size_t idx1 = m.items.size() + 1;
                            if (idx1 <= 31) {
                                if (it.enabled) m.enableFlags |= (1u << idx1);
                                else m.enableFlags &= ~(1u << idx1);
                            }
                            m.items.push_back(std::move(it));
                        }
                        pos = sep + 1;
                    }
                    syncMenuEnableFlagsToRam(m);
                    break;
                }
            }
            return true;
        }
        case 0xA935: { // _InsertMenu(menu, beforeID)
            int16_t beforeID = static_cast<int16_t>(cpu_.pop16());
            uint32_t h       = cpu_.pop32() & 0x00FFFFFFu;
            for (size_t i = 0; i < menus_.size(); ++i) {
                if (menus_[i].handle == h) {
                    if (beforeID == -1) {
                        menus_[i].inMenuBar = false; // Hierarchical / pop-up submenu (not in top bar!)
                    } else {
                        menus_[i].inMenuBar = true;
                        if (beforeID > 0) {
                            HLEMenu moved = std::move(menus_[i]);
                            menus_.erase(menus_.begin() + static_cast<ptrdiff_t>(i));
                            size_t ins = menus_.size();
                            for (size_t j = 0; j < menus_.size(); ++j) {
                                if (menus_[j].menuID == beforeID) { ins = j; break; }
                            }
                            menus_.insert(menus_.begin() + static_cast<ptrdiff_t>(ins), std::move(moved));
                        }
                    }
                    break;
                }
            }
            return true;
        }
        case 0xA948: { // _CalcMenuSize(theMenu)
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t mp = h ? mem_.derefHandle(h) : 0;
            uint32_t mprocH = (mp && mem_.getHandleSize(h) >= 10) ? (mem_.read32(mp + 6) & 0x00FFFFFFu) : 0;
            uint32_t mprocAddr = mprocH ? (mem_.derefHandle(mprocH) & 0x00FFFFFFu) : 0;
            if (mprocAddr >= 0x000400u && mprocAddr < RAM_SIZE) {
                uint32_t scratch = mem_.newPtr(12, true);
                bool okMdef = false;
                if (scratch) {
                    okMdef = callMenuDefProc(mprocAddr, 2 /*mSizeMsg*/, h, scratch, 0, scratch + 8);
                    mem_.disposePtr(scratch);
                }
                if (okMdef) return true;
            }
            for (const auto& m : menus_) {
                if (m.handle == h) {
                    int maxW = BitmapFonts::stringWidth(FONT_CHICAGO, m.title) + 16;
                    for (const auto& it : m.items) {
                        maxW = std::max(maxW, BitmapFonts::stringWidth(FONT_CHICAGO, it.text) + 32);
                    }
                    int totH = static_cast<int>(m.items.size()) * 16;
                    if (mp && mem_.getHandleSize(h) >= 6) {
                        mem_.write16(mp + 2, static_cast<uint16_t>(maxW));
                        mem_.write16(mp + 4, static_cast<uint16_t>(totH));
                    }
                    break;
                }
            }
            return true;
        }
        case 0xA937: // _DrawMenuBar
            drawAppMenuBar();
            return true;
        case 0xA938: { // _HiliteMenu(menuID)
            hilitedMenuID_ = static_cast<int16_t>(cpu_.pop16());
            drawAppMenuBar();
            return true;
        }
        case 0xA94C: { // _FlashMenuBar(menuID)
            int16_t mid = static_cast<int16_t>(cpu_.pop16());
            hilitedMenuID_ = (hilitedMenuID_ == mid) ? 0 : mid;
            drawAppMenuBar();
            return true;
        }
        case 0xA93D: { // _MenuSelect(startPt) -> long (menuID<<16 | item)
            if (!menuTrack_.active) {
                uint32_t ptVal = mem_.read32(cpu_.a[7]);
                int16_t startH = static_cast<int16_t>(ptVal & 0xFFFF);
                int x = 10;
                int foundIdx = -1;
                int foundX = 10;
                for (size_t i = 0; i < menus_.size(); ++i) {
                    const auto& m = menus_[i];
                    if (!m.inMenuBar) continue;
                    int w = BitmapFonts::stringWidth(FONT_CHICAGO, m.title);
                    if (startH >= x - 6 && startH <= x + w + 6) {
                        foundIdx = static_cast<int>(i);
                        foundX = x - 6;
                        break;
                    }
                    x += w + 14;
                }
                if (foundIdx < 0) {
                    cpu_.pop32();
                    mem_.write32(cpu_.a[7], 0);
                    return true;
                }
                const HLEMenu& m = menus_[static_cast<size_t>(foundIdx)];
                HLEMenu eff = effectiveMenuForDisplay(m);
                bool hasExitImmersive = (immersiveMode_ && isAppleMenu(m));
                uint32_t mp = m.handle ? mem_.derefHandle(m.handle) : 0;
                uint32_t mprocH = (mp && mem_.getHandleSize(m.handle) >= 10) ? (mem_.read32(mp + 6) & 0x00FFFFFFu) : 0;
                uint32_t mprocAddr = mprocH ? (mem_.derefHandle(mprocH) & 0x00FFFFFFu) : 0;
                bool hasCustomMDEF = !hasExitImmersive && (mprocAddr >= 0x000400u && mprocAddr < RAM_SIZE);
                if (!hasCustomMDEF && eff.items.empty()) {
                    cpu_.pop32();
                    mem_.write32(cpu_.a[7], 0);
                    return true;
                }

                MacRect mr{};
                if (hasCustomMDEF && mp) {
                    int mw = 120, mh = static_cast<int>(m.items.size()) * 16 + 2;
                    int rmw = static_cast<int>(mem_.read16(mp + 2));
                    int rmh = static_cast<int>(mem_.read16(mp + 4));
                    if (rmw > 8) mw = rmw;
                    if (rmh > 8) mh = rmh;
                    int sw = static_cast<int>(mem_.screenWidth());
                    int sh = static_cast<int>(mem_.screenHeight());
                    int left = std::clamp(foundX, 2, std::max(2, sw - mw - 4));
                    int bot = std::min(sh - 4, 20 + mh);
                    mr = {20, static_cast<int16_t>(left), static_cast<int16_t>(bot), static_cast<int16_t>(left + mw)};
                } else {
                    mr = computeMenuRect(eff, foundX, 20, 100);
                }

                menuTrack_ = {};
                menuTrack_.active = true;
                menuTrack_.isPopUp = false;
                menuTrack_.menuIdx = static_cast<size_t>(foundIdx);
                menuTrack_.menuHandle = m.handle;
                menuTrack_.mdefProc = hasCustomMDEF ? mprocAddr : 0;
                menuTrack_.menuID = m.menuID;
                menuTrack_.menuRect = mr;
                menuTrack_.chosenItem = 0;
                menuTrack_.exitImmersiveItem = hasExitImmersive ? static_cast<int16_t>(eff.items.size()) : 0;

                hilitedMenuID_ = m.menuID;
                drawAppMenuBar();
                saveMenuPixels(mr, false);

                if (hasCustomMDEF) {
                    menuTrack_.rectRamAddr = mem_.newPtr(12, true);
                    menuTrack_.itemRamAddr = menuTrack_.rectRamAddr ? (menuTrack_.rectRamAddr + 8) : 0;
                    if (menuTrack_.rectRamAddr) {
                        mem_.writeRect(menuTrack_.rectRamAddr, mr);
                        mem_.write16(menuTrack_.itemRamAddr, 0);
                        PortSurface savedSurf = qd_.targetSurface();
                        qd_.clearTargetSurface();
                        GrafState saved = qd_.state();
                        qd_.resetClip(); qd_.setOrigin(0, 0); qd_.penNormal();
                        qd_.setForeColor({0, 0, 0}); qd_.setBackColor({255, 255, 255});
                        qd_.fillRect({static_cast<int16_t>(mr.top + 2), mr.right,
                                      static_cast<int16_t>(mr.bottom + 2), static_cast<int16_t>(mr.right + 2)}, QuickDraw::PAT_BLACK);
                        qd_.fillRect({mr.bottom, static_cast<int16_t>(mr.left + 2),
                                      static_cast<int16_t>(mr.bottom + 2), static_cast<int16_t>(mr.right + 2)}, QuickDraw::PAT_BLACK);
                        qd_.fillRect(mr, QuickDraw::PAT_WHITE);
                        qd_.frameRect(mr);
                        qd_.state() = saved;
                        qd_.setTargetSurface(savedSurf);
                        if (!callMenuDefProc(mprocAddr, 0 /*mDrawMsg*/, m.handle, menuTrack_.rectRamAddr, 0, menuTrack_.itemRamAddr)) {
                            // Custom MDEF failed -> fall back cleanly to built-in Mac OS 7.5.5 menu renderer!
                            menuTrack_.mdefProc = 0;
                            drawStandardMenuBox(eff, mr, 0);
                        }
                    }
                } else {
                    drawStandardMenuBox(eff, mr, 0);
                }
            }
            return trackStandardMenuLoop(false);
        }
        case 0xA80B: { // _PopUpMenuSelect(menu, top, left, popUpItem) -> long
            if (!menuTrack_.active) {
                int16_t popUpItem = static_cast<int16_t>(mem_.read16(cpu_.a[7] + 0));
                int16_t left      = static_cast<int16_t>(mem_.read16(cpu_.a[7] + 2));
                int16_t top       = static_cast<int16_t>(mem_.read16(cpu_.a[7] + 4));
                uint32_t h        = mem_.read32(cpu_.a[7] + 6) & 0x00FFFFFFu;

                int foundIdx = -1;
                for (size_t i = 0; i < menus_.size(); ++i) {
                    if (menus_[i].handle == h) { foundIdx = static_cast<int>(i); break; }
                }
                if (foundIdx < 0 || menus_[static_cast<size_t>(foundIdx)].items.empty()) {
                    cpu_.pop16(); cpu_.pop16(); cpu_.pop16(); cpu_.pop32();
                    mem_.write32(cpu_.a[7], 0);
                    return true;
                }

                const HLEMenu& m = menus_[static_cast<size_t>(foundIdx)];
                int alignIdx = std::clamp<int>(popUpItem, 1, static_cast<int>(m.items.size())) - 1;
                int menuTop = static_cast<int>(top) - alignIdx * 16;
                MacRect mr = computeMenuRect(m, left, menuTop, 96);

                menuTrack_ = {};
                menuTrack_.active = true;
                menuTrack_.isPopUp = true;
                menuTrack_.menuIdx = static_cast<size_t>(foundIdx);
                menuTrack_.menuHandle = m.handle;
                menuTrack_.mdefProc = 0;
                menuTrack_.menuID = m.menuID;
                menuTrack_.menuRect = mr;
                menuTrack_.chosenItem = static_cast<int16_t>(alignIdx + 1);

                saveMenuPixels(mr, false);
                drawStandardMenuBox(m, mr, menuTrack_.chosenItem);
            }
            return trackStandardMenuLoop(true);
        }
        case 0xA93E: { // _MenuKey(ch) -> long (searches enabled menus + hierarchical submenus, flashes menu bar!)
            char ch = static_cast<char>(cpu_.pop16() & 0xFF);
            if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
            uint32_t result = 0;
            int16_t flashMenuID = 0;
            if (ch != 0) {
                for (const auto& m : menus_) {
                    if (!m.inMenuBar || (m.enableFlags & 1u) == 0) continue;
                    for (size_t i = 0; i < m.items.size(); ++i) {
                        const auto& it = m.items[i];
                        if (!it.enabled || it.isSeparator) continue;
                        if (it.cmdKey == 0x1B && it.markChar != 0) {
                            int subIdx = findMenuIndexByID(static_cast<int16_t>(it.markChar));
                            if (subIdx >= 0) {
                                const auto& sm = menus_[static_cast<size_t>(subIdx)];
                                if ((sm.enableFlags & 1u) != 0) {
                                    for (size_t j = 0; j < sm.items.size(); ++j) {
                                        const auto& sit = sm.items[j];
                                        if (!sit.enabled || sit.isSeparator || sit.cmdKey == 0x1B) continue;
                                        char sk = sit.cmdKey;
                                        if (sk >= 'a' && sk <= 'z') sk = static_cast<char>(sk - 'a' + 'A');
                                        if (sk == ch) {
                                            result = (static_cast<uint32_t>(static_cast<uint16_t>(sm.menuID)) << 16) |
                                                     static_cast<uint32_t>(j + 1);
                                            flashMenuID = m.menuID;
                                            break;
                                        }
                                    }
                                }
                            }
                            if (result) break;
                            continue;
                        }
                        char k = it.cmdKey;
                        if (k >= 'a' && k <= 'z') k = static_cast<char>(k - 'a' + 'A');
                        if (k == ch) {
                            result = (static_cast<uint32_t>(static_cast<uint16_t>(m.menuID)) << 16) |
                                     static_cast<uint32_t>(i + 1);
                            flashMenuID = m.menuID;
                            break;
                        }
                    }
                    if (result) break;
                }
            }
            if (result && flashMenuID != 0) {
                hilitedMenuID_ = flashMenuID;
                drawAppMenuBar();
            }
            mem_.write32(cpu_.a[7], result);
            return true;
        }
        case 0xA93B: { mem_.write32(cpu_.a[7], mem_.newHandle(8, true)); return true; } // _GetMenuBar() -> Handle
        case 0xA93C: { cpu_.pop32(); return true; } // _SetMenuBar(menuList)
        case 0xA9C0: { // _GetNewMBar(menuBarID) -> Handle
            int16_t mbarID = static_cast<int16_t>(cpu_.pop16());
            menus_.clear();
            uint32_t mbH = loadResourceHandle(fourCC("MBAR"), mbarID);
            std::vector<uint8_t> mbBytes;
            if (mbH) {
                uint32_t p = mem_.derefHandle(mbH);
                uint32_t sz = mem_.getHandleSize(mbH);
                if (p && sz >= 2) {
                    mbBytes.resize(sz);
                    mem_.readBytes(p, mbBytes.data(), sz);
                }
            } else if (const ResourceEntry* res = findAppResource(fourCC("MBAR"), mbarID); res && res->data.size() >= 2) {
                mbBytes = res->data;
            }
            if (mbBytes.size() >= 2) {
                uint16_t count = static_cast<uint16_t>((static_cast<uint16_t>(mbBytes[0]) << 8) | mbBytes[1]);
                for (uint16_t i = 0; i < count && (2u + static_cast<size_t>(i + 1) * 2u) <= mbBytes.size(); ++i) {
                    int16_t mid = static_cast<int16_t>((static_cast<uint16_t>(mbBytes[2 + i * 2]) << 8) |
                                                       mbBytes[3 + i * 2]);
                    uint32_t h = loadResourceHandle(fourCC("MENU"), mid);
                    if (!h) {
                        h = mem_.newHandle(16, true);
                        uint32_t mp = mem_.derefHandle(h);
                        if (mp) {
                            mem_.write16(mp + 0, static_cast<uint16_t>(mid));
                            mem_.write32(mp + 10, 0xFFFFFFFFu);
                        }
                    }
                    HLEMenu m;
                    m.handle = h;
                    m.menuID = mid;
                    m.inMenuBar = true;
                    uint32_t mp = h ? mem_.derefHandle(h) : 0;
                    uint32_t msz = h ? mem_.getHandleSize(h) : 0;
                    if (mp && msz >= 15) {
                        std::vector<uint8_t> mbuf(msz);
                        mem_.readBytes(mp, mbuf.data(), msz);
                        parseMenuResourceBytes(mbuf.data(), mbuf.size(), m);
                    } else if (const ResourceEntry* mres = findAppResource(fourCC("MENU"), mid); mres && mres->data.size() >= 15) {
                        parseMenuResourceBytes(mres->data.data(), mres->data.size(), m);
                    }
                    menus_.push_back(std::move(m));
                }
            }
            mem_.write32(cpu_.a[7], mem_.newHandle(8, true));
            return true;
        }
        case 0xA943: { // _GetItemMark(theMenu, item, VAR markChar)
            uint32_t markPtr = cpu_.pop32() & 0x00FFFFFFu;
            int16_t item     = static_cast<int16_t>(cpu_.pop16());
            uint32_t h       = cpu_.pop32() & 0x00FFFFFFu;
            uint16_t mk = 0;
            for (const auto& m : menus_) {
                if (m.handle == h && item >= 1 && item <= static_cast<int16_t>(m.items.size())) {
                    const auto& it = m.items[static_cast<size_t>(item - 1)];
                    mk = it.markChar ? static_cast<uint16_t>(it.markChar) : (it.checked ? 0x0012u : 0u);
                    break;
                }
            }
            if (markPtr) mem_.write16(markPtr, mk);
            return true;
        }
        case 0xA944: { // _SetItemMark(theMenu, item, markChar)
            uint8_t mark = static_cast<uint8_t>(cpu_.pop16() & 0xFFu);
            int16_t item = static_cast<int16_t>(cpu_.pop16());
            uint32_t h   = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& m : menus_) {
                if (m.handle == h && item >= 1 && item <= static_cast<int16_t>(m.items.size())) {
                    auto& it = m.items[static_cast<size_t>(item - 1)];
                    it.markChar = mark;
                    if (it.cmdKey != 0x1B) it.checked = (mark != 0);
                    break;
                }
            }
            return true;
        }
        case 0xA946: { // _GetItem(theMenu, item, VAR itemString)
            uint32_t sPtr = cpu_.pop32();
            int16_t item = static_cast<int16_t>(cpu_.pop16());
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            std::string txt;
            for (const auto& m : menus_) {
                if (m.handle == h && item >= 1 && item <= static_cast<int16_t>(m.items.size())) {
                    txt = m.items[static_cast<size_t>(item - 1)].text;
                    break;
                }
            }
            if (sPtr) mem_.writePString(sPtr, txt);
            return true;
        }
        case 0xA947: { // _SetItem(theMenu, item, itemString)
            uint32_t sPtr = cpu_.pop32();
            int16_t item = static_cast<int16_t>(cpu_.pop16());
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            std::string txt = sPtr ? mem_.readPString(sPtr) : "";
            for (auto& m : menus_) {
                if (m.handle == h && item >= 1 && item <= static_cast<int16_t>(m.items.size())) {
                    m.items[static_cast<size_t>(item - 1)].text = txt;
                    break;
                }
            }
            return true;
        }
        case 0xA84E: { // _GetItemCmd(theMenu, item, VAR cmdChar)
            uint32_t cmdPtr = cpu_.pop32() & 0x00FFFFFFu;
            int16_t item    = static_cast<int16_t>(cpu_.pop16());
            uint32_t h      = cpu_.pop32() & 0x00FFFFFFu;
            uint16_t ck = 0;
            for (const auto& m : menus_) {
                if (m.handle == h && item >= 1 && item <= static_cast<int16_t>(m.items.size())) {
                    ck = static_cast<uint8_t>(m.items[static_cast<size_t>(item - 1)].cmdKey);
                    break;
                }
            }
            if (cmdPtr) mem_.write16(cmdPtr, ck);
            return true;
        }
        case 0xA84F: { // _SetItemCmd(theMenu, item, cmdChar)
            char cmd     = static_cast<char>(cpu_.pop16() & 0xFFu);
            int16_t item = static_cast<int16_t>(cpu_.pop16());
            uint32_t h   = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& m : menus_) {
                if (m.handle == h && item >= 1 && item <= static_cast<int16_t>(m.items.size())) {
                    auto& it = m.items[static_cast<size_t>(item - 1)];
                    it.cmdKey = cmd;
                    if (cmd == 0x1B) it.checked = false;
                    break;
                }
            }
            return true;
        }
        case 0xA932: { // _DisposMenu(theMenu)
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            menus_.erase(std::remove_if(menus_.begin(), menus_.end(),
                                        [h](const HLEMenu& m) { return m.handle == h; }),
                         menus_.end());
            if (h) mem_.disposeHandle(h);
            return true;
        }
        case 0xA936: { // _DeleteMenu(menuID)
            int16_t mid = static_cast<int16_t>(cpu_.pop16());
            for (auto& m : menus_) {
                if (m.menuID == mid) m.inMenuBar = false;
            }
            return true;
        }
        case 0xA939: // _EnableItem(theMenu, item)
        case 0xA93A: { // _DisableItem(theMenu, item)
            int16_t item = static_cast<int16_t>(cpu_.pop16());
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            bool en = (op == 0xA939);
            for (auto& m : menus_) {
                if (m.handle == h) {
                    if (item == 0) {
                        if (en) m.enableFlags |= 1u;
                        else    m.enableFlags &= ~1u;
                    } else if (item >= 1 && item <= static_cast<int16_t>(m.items.size())) {
                        m.items[static_cast<size_t>(item - 1)].enabled = en;
                        if (item <= 31) {
                            if (en) m.enableFlags |= (1u << item);
                            else    m.enableFlags &= ~(1u << item);
                        }
                    }
                    syncMenuEnableFlagsToRam(m);
                    break;
                }
            }
            return true;
        }
        case 0xA945: { // _CheckItem(theMenu, item, checked)
            bool chk = (cpu_.pop16() & 0xFF00u) != 0;
            int16_t item = static_cast<int16_t>(cpu_.pop16());
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& m : menus_) {
                if (m.handle == h && item >= 1 && item <= static_cast<int16_t>(m.items.size())) {
                    auto& it = m.items[static_cast<size_t>(item - 1)];
                    it.checked = chk;
                    if (it.cmdKey != 0x1B) it.markChar = chk ? static_cast<uint8_t>(0x12) : 0u;
                    break;
                }
            }
            return true;
        }
        case 0xA949: { // _GetMHandle(menuID) -> MenuHandle
            int16_t mid = static_cast<int16_t>(cpu_.pop16());
            uint32_t h = 0;
            for (const auto& m : menus_) if (m.menuID == mid) { h = m.handle; break; }
            mem_.write32(cpu_.a[7], h);
            return true;
        }
        case 0xA950: { // _CountMItems(theMenu) -> int16
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            uint16_t cnt = 0;
            for (const auto& m : menus_) if (m.handle == h) { cnt = static_cast<uint16_t>(m.items.size()); break; }
            mem_.write16(cpu_.a[7], cnt);
            return true;
        }
        case 0xA9BF: { // _GetMenu(resourceID) -> MenuHandle
            int16_t id = static_cast<int16_t>(cpu_.pop16());
            uint32_t h = loadResourceHandle(fourCC("MENU"), id);
            if (!h) {
                h = mem_.newHandle(16, true);
                uint32_t mp = mem_.derefHandle(h);
                if (mp) {
                    mem_.write16(mp + 0, static_cast<uint16_t>(id));
                    mem_.write32(mp + 10, 0xFFFFFFFFu);
                }
            }
            bool exists = false;
            for (const auto& m : menus_) if (m.handle == h) { exists = true; break; }
            if (!exists) {
                HLEMenu m;
                m.handle = h;
                m.menuID = id;
                uint32_t mp = h ? mem_.derefHandle(h) : 0;
                uint32_t msz = h ? mem_.getHandleSize(h) : 0;
                if (mp && msz >= 15) {
                    std::vector<uint8_t> mbuf(msz);
                    mem_.readBytes(mp, mbuf.data(), msz);
                    parseMenuResourceBytes(mbuf.data(), mbuf.size(), m);
                } else if (const ResourceEntry* res = findAppResource(fourCC("MENU"), id); res && res->data.size() >= 15) {
                    parseMenuResourceBytes(res->data.data(), res->data.size(), m);
                }
                menus_.push_back(std::move(m));
            }
            mem_.write32(cpu_.a[7], h);
            return true;
        }
        case 0xA94A: // legacy alias
        case 0xA94B: { // _PlotIcon(theRect, theIcon)
            uint32_t iconH = cpu_.pop32();
            uint32_t rectP = cpu_.pop32();
            if (iconH && rectP) {
                uint32_t ip = mem_.derefHandle(iconH);
                if (ip && mem_.getHandleSize(iconH) >= 128) {
                    MacRect r = mem_.readRect(rectP);
                    uint8_t iconBits[128];
                    mem_.readBytes(ip, iconBits, 128);
                    syncQuickDrawFromPort(currentPort_);
                    qd_.drawIcon32(iconBits, nullptr, r.left, r.top, false);
                }
            }
            return true;
        }
        case 0xA826: { // _InsertMenuItem(theMenu, itemString, afterItem)
            int16_t afterItem = static_cast<int16_t>(cpu_.pop16());
            uint32_t strPtr   = cpu_.pop32();
            uint32_t h        = cpu_.pop32() & 0x00FFFFFFu;
            std::string txt   = strPtr ? mem_.readPString(strPtr) : "";
            for (auto& m : menus_) {
                if (m.handle == h) {
                    HLEMenuItem it = parseMenuItemSpec(txt);
                    size_t idx = std::min<size_t>(std::max<int>(0, afterItem), m.items.size());
                    m.items.insert(m.items.begin() + static_cast<ptrdiff_t>(idx), std::move(it));
                    break;
                }
            }
            return true;
        }
        case 0xA952: { // _DeleteMenuItem(theMenu, item)
            int16_t item = static_cast<int16_t>(cpu_.pop16());
            uint32_t h   = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& m : menus_) {
                if (m.handle == h && item >= 1 && item <= static_cast<int16_t>(m.items.size())) {
                    m.items.erase(m.items.begin() + (item - 1));
                    break;
                }
            }
            return true;
        }
        case 0xA942: { // _SetItemStyle(menu, item, style)
            uint8_t st   = static_cast<uint8_t>(cpu_.pop16() & 0xFFu);
            int16_t item = static_cast<int16_t>(cpu_.pop16());
            uint32_t h   = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& m : menus_) {
                if (m.handle == h && item >= 1 && item <= static_cast<int16_t>(m.items.size())) {
                    m.items[static_cast<size_t>(item - 1)].style = st;
                    break;
                }
            }
            return true;
        }
        case 0xA94D: { cpu_.pop32(); cpu_.pop32(); return true; } // _AddResMenu
    }
    return false;
}

bool Toolbox::handleEventTrap(uint16_t op) {
    auto writeEventRecord = [&](uint32_t evPtr, const MacEvent& ev) {
        mem_.write16(evPtr + 0, ev.what);
        mem_.write32(evPtr + 2, ev.message);
        mem_.write32(evPtr + 6, ev.when);
        mem_.writePoint(evPtr + 10, ev.where);
        mem_.write16(evPtr + 14, ev.modifiers);
    };

    switch (op) {
        case 0xA970: // _GetNextEvent(eventMask, VAR theEvent) -> Boolean
        case 0xA971: // _EventAvail(eventMask, VAR theEvent) -> Boolean
        case 0xA860: { // _WaitNextEvent(eventMask, VAR theEvent, sleep, mouseRgn) -> Boolean
            uint32_t sleep = 0;
            if (op == 0xA860) {
                cpu_.pop32(); // mouseRgn
                sleep = cpu_.pop32();
            }
            uint32_t evPtr = cpu_.pop32();
            uint16_t mask  = cpu_.pop16();

            MacEvent out;
            out.what = nullEvent;
            out.when = ticks_;
            out.where = mousePos_;
            out.modifiers = curModifiers_;
            bool gotEvent = false;

            // Check queued user events first (bit 10 = highLevelEventMask 0x0400 for kHighLevelEvent=23!)
            for (auto it = events_.begin(); it != events_.end(); ++it) {
                bool matches = (it->what == kHighLevelEvent)
                    ? ((mask & 0x0400u) != 0)
                    : (it->what < 16 && (mask & (1u << it->what)) != 0);
                if (matches) {
                    out = *it;
                    // Refresh fields mutated in-place in RAM after _PPostEvent (e.g. DinoPark Tycoon)!
                    if (out.evQElPtr) {
                        out.what      = mem_.read16(out.evQElPtr + 6);
                        out.message   = mem_.read32(out.evQElPtr + 8);
                        out.when      = mem_.read32(out.evQElPtr + 12);
                        out.where     = mem_.readPoint(out.evQElPtr + 16);
                        out.modifiers = mem_.read16(out.evQElPtr + 20);
                    }
                    if (op != 0xA971) events_.erase(it);
                    gotEvent = true;
                    break;
                }
            }

            // If no user event, synthesize updateEvt for any dirty window!
            // Clear needsUpdate on consumption (not EventAvail) so apps ignoring updateEvt don't spin infinitely.
            if (!gotEvent && (mask & (1u << updateEvt))) {
                for (auto& w : windows_) {
                    if (w.visible && w.needsUpdate) {
                        out.what = updateEvt;
                        out.message = w.ptr;
                        out.when = ticks_;
                        out.where = mousePos_;
                        out.modifiers = curModifiers_;
                        if (op != 0xA971) w.needsUpdate = false;
                        gotEvent = true;
                        break;
                    }
                }
            }

            writeEventRecord(evPtr, out);
            if (gotEvent && (out.what == keyDown || out.what == autoKey)) {
                lastKeyDownModifiers_ = out.modifiers;
            }
            mem_.write16(cpu_.a[7], gotEvent ? 0x0100 : 0x0000);
            if (gotEvent) {
                consecutiveNullEvents_ = 0;
                if (op != 0xA971 && out.what != nullEvent && breakOnEvent_) {
                    breakOnEventHit_ = true;
                    idleYieldFrame_ = true;
                    cpu_.requestYield();
                }
            } else if (op != 0xA971) {
                consecutiveNullEvents_++;
                bool fastIdle = (isSpeedUnlocked() || turboSpeed_) && (op == 0xA860 && sleep > 0);
                if (fastIdle || consecutiveNullEvents_ >= 4) {
                    idleYieldFrame_ = true;
                    if (isSpeedUnlocked() || turboSpeed_) cpu_.requestYield();
                }
            }
            return true;
        }
        case 0xA972: { // _GetMouse(VAR mouseLoc)
            uint32_t ptPtr = cpu_.pop32();
            syncQuickDrawFromPort(currentPort_);
            MacPoint local = {
                static_cast<int16_t>(mousePos_.v - qd_.state().origin.v),
                static_cast<int16_t>(mousePos_.h - qd_.state().origin.h)
            };
            mem_.writePoint(ptPtr, local);
            return true;
        }
        case 0xA973: // _StillDown() -> Boolean
        case 0xA974: // _Button() -> Boolean
        case 0xA977: { // _WaitMouseUp() -> Boolean
            mem_.write16(cpu_.a[7], mouseBtnDown_ ? 0x0100 : 0x0000);
            return true;
        }
        case 0xA975: { // _TickCount() -> uint32
            mem_.write32(cpu_.a[7], ticks_);
            // Yield frame early when an app busy-waits in a tight TickCount() loop
            // (e.g. Shufflepuck Café / MacPaint 2.0 splash/animation delays: ~100x lower host CPU!)
            if ((isSpeedUnlocked() || turboSpeed_) &&
                (cursorHideLevel_ >= 0 || cursorHiddenConsecutiveFrames_ >= 1) &&
                cdefDepth_ == 0 && dbBackDepth_ == 0 && userItemDepth_ == 0) {
                if (++consecutiveTickPolls_ >= 16) {
                    idleYieldFrame_ = true;
                    cpu_.requestYield();
                }
            }
            return true;
        }
        case 0xA976: { // _GetKeys(VAR theKeys)
            uint32_t p = cpu_.pop32();
            if (p) mem_.writeBytes(p, keyMap_.data(), 16);
            return true;
        }
        case 0xA9B3: { cpu_.pop32(); cpu_.pop32(); return true; } // _SystemClick
        case 0xA9B4: return true; // _SystemTask
        case 0xA9B2: { cpu_.pop32(); mem_.write16(cpu_.a[7], 0x0000); return true; } // _SystemEvent
    }
    return false;
}

uint32_t Toolbox::loadResourceHandle(uint32_t type, int16_t id) {
    return vfs_.loadResourceHandle(mem_, type, id, false, resLoadEnabled_);
}

bool Toolbox::handleResourceTrap(uint16_t op) {
    // If releasing a loaded CODE segment handle (e.g. Shufflepuck Café's CODE 4 decryptor),
    // evict it from loadedSegments_ and restore its jump table entries so _LoadSeg reloads via _GetResource!
    if (op == 0xA9A3) {
        uint32_t h = mem_.read32(cpu_.a[7]) & 0x00FFFFFFu;
        for (auto it = loadedSegHandles_.begin(); it != loadedSegHandles_.end(); ) {
            if (it->second == h) {
                int16_t segID = it->first;
                loadedSegments_.erase(segID);
                if (jtAddr_ && jtInitialBytes_.size() == jtSize_) {
                    for (uint32_t off = 0; off + 8 <= jtSize_; off += 8) {
                        // Only revert JT entries that are STILL patched to JMP into segID!
                        // Never overwrite an unloaded entry the app explicitly rewrote (e.g. Shufflepuck CODE 4 -> CODE 1)!
                        if (mem_.read16(jtAddr_ + off + 2) == 0x4EF9u &&
                            static_cast<int16_t>(mem_.read16(jtAddr_ + off)) == segID) {
                            mem_.writeBytes(jtAddr_ + off, jtInitialBytes_.data() + off, 8);
                        }
                    }
                }
                it = loadedSegHandles_.erase(it);
            } else {
                ++it;
            }
        }
    }

    // Delegate all multi-file Resource Manager traps to MacVFS first
    if (vfs_.handleResourceTrap(op, cpu_, mem_, resLoadEnabled_)) {
        if (op == 0xA99B) {
            mem_.write8(0x0A5Eu, resLoadEnabled_ ? 0xFFu : 0x00u);
        }
        return true;
    }

    switch (op) {
        case 0xA9BC: { // _GetPicture(picID) -> PicHandle
            int16_t id = static_cast<int16_t>(cpu_.pop16());
            mem_.write32(cpu_.a[7], loadResourceHandle(fourCC("PICT"), id));
            return true;
        }
        case 0xA9B9: { // _GetCursor(cursorID) -> CursHandle
            int16_t id = static_cast<int16_t>(cpu_.pop16());
            uint32_t h = loadResourceHandle(fourCC("CURS"), id);
            if (!h && id >= 1 && id <= 4) {
                h = mem_.newHandle(68, true);
                if (h) {
                    CursorType ct = (id == 1) ? CURSOR_IBEAM : (id == 2 || id == 3 ? CURSOR_CROSS : CURSOR_WATCH);
                    const MacCursor& sc = QuickDraw::standardCursor(ct);
                    uint32_t p = mem_.derefHandle(h);
                    for (int r = 0; r < 16; ++r) {
                        mem_.write16(p + static_cast<uint32_t>(r * 2), sc.data[r]);
                        mem_.write16(p + 32u + static_cast<uint32_t>(r * 2), sc.mask[r]);
                    }
                    mem_.write16(p + 64, static_cast<uint16_t>(sc.hotV));
                    mem_.write16(p + 66, static_cast<uint16_t>(sc.hotH));
                }
                mem_.write16(lm::ResErr, 0);
            }
            mem_.write32(cpu_.a[7], h);
            return true;
        }
        case 0xA9B8: { // _GetPattern(patID) -> PatHandle
            int16_t id = static_cast<int16_t>(cpu_.pop16());
            mem_.write32(cpu_.a[7], loadResourceHandle(fourCC("PAT "), id));
            return true;
        }
        case 0xA9BB: { // _GetIcon(iconID) -> Handle
            int16_t id = static_cast<int16_t>(cpu_.pop16());
            mem_.write32(cpu_.a[7], loadResourceHandle(fourCC("ICON"), id));
            return true;
        }
        case 0xA9BA: { // _GetString(stringID) -> StringHandle
            int16_t id = static_cast<int16_t>(cpu_.pop16());
            mem_.write32(cpu_.a[7], loadResourceHandle(fourCC("STR "), id));
            return true;
        }
        case 0xA9F0: { // _LoadSeg(segID)
            int16_t segID = static_cast<int16_t>(cpu_.pop16());
            // When called through a _LoadSeg patch -> JMP old _LoadSeg ROM trampoline,
            // trampolineReturnPC_ holds the jump-table return PC (jtEntry + 8)!
            uint32_t callerPC = trampolineReturnPC_ ? trampolineReturnPC_ : (cpu_.pc & 0x00FFFFFFu);
            uint32_t jtEntry = (callerPC >= 8) ? (callerPC - 8) : 0;
            bool fromJT = (jtAddr_ != 0 && jtEntry >= jtAddr_ && jtEntry + 8 <= jtAddr_ + jtSize_);
            uint16_t entryOffset = fromJT ? mem_.read16(jtEntry) : 0;

            // If already loaded, jump directly
            if (auto it = loadedSegments_.find(segID); it != loadedSegments_.end()) {
                if (fromJT) cpu_.pc = it->second + entryOffset;
                return true;
            }

            // If the app patched _GetResource (0xA9A0, e.g., Shufflepuck Café's CODE 4 decryptor),
            // route CODE segment loading through the patched _GetResource before finalizing!
            auto getResPatch = patchedTraps_.find(0xA9A0);
            if (getResPatch != patchedTraps_.end() && getResPatch->second != 0 && loadSegFinishTramp_ != 0) {
                pendingLoadSeg_ = {true, segID, jtEntry, fromJT, callerPC};
                cpu_.push32(0); // Handle return slot
                cpu_.push32(fourCC("CODE"));
                cpu_.push16(static_cast<uint16_t>(segID));
                cpu_.push32(loadSegFinishTramp_);
                cpu_.pc = getResPatch->second & 0x00FFFFFFu;
                return true;
            }

            uint32_t codeAddr = loadCodeSegment(segID);
            if (codeAddr) {
                if (fromJT) {
                    cpu_.pc = codeAddr + entryOffset;
                }
            } else {
                cpu_.halted = true;
                cpu_.lastError = "LoadSeg failed for CODE " + std::to_string(segID);
            }
            return true;
        }
        case 0xA9F1: { // _UnloadSeg(routineAddr)
            uint32_t rAddr = cpu_.pop32() & 0x00FFFFFFu;
            int16_t targetSeg = 0;
            if (jtAddr_ && rAddr >= jtAddr_ && rAddr + 6 <= jtAddr_ + jtSize_) {
                uint32_t eOff = ((rAddr - jtAddr_) / 8u) * 8u;
                if (mem_.read16(jtAddr_ + eOff + 2) == 0x4EF9) {
                    targetSeg = static_cast<int16_t>(mem_.read16(jtAddr_ + eOff));
                }
            }
            if (targetSeg > 1) { // Never unload CODE 1 via _UnloadSeg unless explicitly released
                loadedSegments_.erase(targetSeg);
                loadedSegHandles_.erase(targetSeg);
                if (jtAddr_ && jtInitialBytes_.size() == jtSize_) {
                    for (uint32_t off = 0; off + 8 <= jtSize_; off += 8) {
                        uint16_t w0 = static_cast<uint16_t>((jtInitialBytes_[off] << 8) | jtInitialBytes_[off + 1]);
                        uint16_t w1 = static_cast<uint16_t>((jtInitialBytes_[off + 2] << 8) | jtInitialBytes_[off + 3]);
                        uint16_t w2 = static_cast<uint16_t>((jtInitialBytes_[off + 4] << 8) | jtInitialBytes_[off + 5]);
                        uint16_t w3 = static_cast<uint16_t>((jtInitialBytes_[off + 6] << 8) | jtInitialBytes_[off + 7]);
                        if ((w1 == 0x3F3C && w3 == 0xA9F0 && static_cast<int16_t>(w2) == targetSeg) ||
                            (w1 == 0xA9F0 && static_cast<int16_t>(w0) == targetSeg)) {
                            mem_.writeBytes(jtAddr_ + off, jtInitialBytes_.data() + off, 8);
                        }
                    }
                }
            }
            return true;
        }
        case 0xA9F4: { // _ExitToShell
            stopApplication();
            if (onExitToShell) onExitToShell();
            return true;
        }
        case 0xA9F5: { // _GetAppParms(VAR apName: Str255; VAR apRefNum: Integer; VAR apParam: Handle)
            uint32_t apParamPtr  = cpu_.pop32();
            uint32_t apRefNumPtr = cpu_.pop32();
            uint32_t apNamePtr   = cpu_.pop32();
            if (apNamePtr)   mem_.writePString(apNamePtr, appName_, 31);
            if (apRefNumPtr) mem_.write16(apRefNumPtr, MacVFS::APP_RES_REFNUM);
            if (apParamPtr)  mem_.write32(apParamPtr, mem_.read32(0x0AEC)); // AppParmHandle
            return true;
        }
    }
    return false;
}

HLEDialog* Toolbox::findDialogByPtr(uint32_t ptr) {
    ptr &= 0x00FFFFFFu;
    for (auto& d : dialogs_) {
        if (d.ptr == ptr) return &d;
    }
    return nullptr;
}

void Toolbox::parseDitlItems(HLEDialog& dlg, const uint8_t* data, size_t len) {
    dlg.items.clear();
    if (!data || len < 2) return;
    uint16_t cntMinus1 = static_cast<uint16_t>((static_cast<uint16_t>(data[0]) << 8) | data[1]);
    if (cntMinus1 == 0xFFFF) return;
    int count = static_cast<int>(cntMinus1) + 1;
    size_t pos = 2;
    for (int i = 0; i < count && pos + 14 <= len; ++i) {
        HLEDialogItem it;
        auto rd16 = [&](size_t o) -> int16_t {
            return static_cast<int16_t>((static_cast<uint16_t>(data[o]) << 8) | data[o + 1]);
        };
        it.box.top    = rd16(pos + 4);
        it.box.left   = rd16(pos + 6);
        it.box.bottom = rd16(pos + 8);
        it.box.right  = rd16(pos + 10);
        it.itemType   = static_cast<int16_t>(data[pos + 12]);
        uint8_t dlen  = data[pos + 13];
        pos += 14;
        if (pos + dlen > len) break;
        int baseType = it.itemType & 0x7F;
        if (baseType == 4 || baseType == 5 || baseType == 6 || baseType == 8 || baseType == 16) {
            it.text.assign(reinterpret_cast<const char*>(data + pos), dlen);
        }
        // Allocate a real Handle for item text or control so _GetDItem / _SetIText / _GetIText / _SetCtlValue work cleanly!
        if (baseType == 8 || baseType == 16) {
            it.handle = mem_.newHandle(static_cast<uint32_t>(it.text.size()), true);
            if (it.handle && !it.text.empty()) {
                mem_.writeBytes(mem_.derefHandle(it.handle),
                                reinterpret_cast<const uint8_t*>(it.text.data()), it.text.size());
            }
        } else if (baseType == 4 || baseType == 5 || baseType == 6 || baseType == 7) {
            it.handle = mem_.newHandle(40, true);
            HLEControl ctl;
            ctl.handle = it.handle;
            ctl.windowPtr = dlg.ptr;
            ctl.rect = it.box;
            ctl.title = it.text;
            ctl.procID = (baseType == 4) ? 0 : (baseType == 5 ? 1 : (baseType == 6 ? 2 : 0));
            if (baseType == 7 && dlen >= 2) {
                int16_t resID = static_cast<int16_t>((static_cast<uint16_t>(data[pos]) << 8) | data[pos + 1]);
                if (const ResourceEntry* cr = findAppResource(fourCC("CNTL"), resID); cr && cr->data.size() >= 23) {
                    ctl.value  = static_cast<int16_t>((static_cast<uint16_t>(cr->data[8]) << 8) | cr->data[9]);
                    ctl.maxVal = static_cast<int16_t>((static_cast<uint16_t>(cr->data[12]) << 8) | cr->data[13]);
                    ctl.minVal = static_cast<int16_t>((static_cast<uint16_t>(cr->data[14]) << 8) | cr->data[15]);
                    ctl.procID = static_cast<int16_t>((static_cast<uint16_t>(cr->data[16]) << 8) | cr->data[17]);
                    uint8_t tlen = cr->data[22];
                    if (23u + tlen <= cr->data.size()) {
                        it.text.assign(reinterpret_cast<const char*>(&cr->data[23]), tlen);
                        ctl.title = it.text;
                    }
                }
            }
            syncControlRecordToRam(ctl);
            controls_.push_back(ctl);
        } else if (baseType == 32 && dlen >= 2) {
            int16_t resID = static_cast<int16_t>((static_cast<uint16_t>(data[pos]) << 8) | data[pos + 1]);
            it.handle = loadResourceHandle(fourCC("ICON"), resID);
        } else if (baseType == 64 && dlen >= 2) {
            int16_t resID = static_cast<int16_t>((static_cast<uint16_t>(data[pos]) << 8) | data[pos + 1]);
            it.handle = loadResourceHandle(fourCC("PICT"), resID);
        }
        pos += dlen;
        if (dlen & 1u) pos += 1; // Word-aligned
        dlg.items.push_back(std::move(it));
    }
}

uint32_t Toolbox::createDialogInternal(uint32_t dStorage, const MacRect& bounds, const std::string& title,
                                       bool visible, int16_t procID, bool goAway, uint32_t refCon,
                                       uint32_t itemsHandle, const std::vector<uint8_t>* rawDitl) {
    uint32_t dlgPtr = (dStorage & 0x00FFFFFFu) ? (dStorage & 0x00FFFFFFu) : mem_.newPtr(170, true);
    if (!dlgPtr) return 0;
    MacRect localPort = {0, 0, static_cast<int16_t>(bounds.height()), static_cast<int16_t>(bounds.width())};
    MacRect portBounds = {
        static_cast<int16_t>(-bounds.top),
        static_cast<int16_t>(-bounds.left),
        static_cast<int16_t>(static_cast<int>(mem_.screenHeight()) - bounds.top),
        static_cast<int16_t>(static_cast<int>(mem_.screenWidth()) - bounds.left)
    };
    initGrafPortStruct(dlgPtr, portBounds, localPort, colorQD640Active_);
    mem_.write16(dlgPtr + 108, 2); // windowKind = dialogKind (2)
    mem_.write8(dlgPtr + 110, visible ? 1 : 0);
    mem_.write8(dlgPtr + 111, 1); // hilited
    mem_.write8(dlgPtr + 112, goAway ? 1 : 0);
    {
        int16_t bp = static_cast<int16_t>(procID & 0x000Fu);
        int16_t th = (bp == 1 || bp == 2 || bp == 3) ? 0 : 19;
        MacRect strucR = {static_cast<int16_t>(bounds.top - th), static_cast<int16_t>(bounds.left - 1),
                          static_cast<int16_t>(bounds.bottom + 1), static_cast<int16_t>(bounds.right + 1)};
        mem_.write32(dlgPtr + 114, createRectRegion(strucR));
        mem_.write32(dlgPtr + 118, createRectRegion(bounds));
        mem_.write32(dlgPtr + 122, createRectRegion(bounds));
    }
    mem_.write32(dlgPtr + 148, refCon);
    mem_.write32(dlgPtr + 156, itemsHandle);
    mem_.write32(dlgPtr + 160, 0);
    mem_.write16(dlgPtr + 164, static_cast<uint16_t>(-1));
    mem_.write16(dlgPtr + 168, 1); // aDefItem = 1

    HLEWindow win;
    win.ptr = dlgPtr;
    win.contentRect = bounds;
    win.title = title;
    win.visible = visible;
    win.hilited = true;
    win.hasGoAway = goAway;
    win.procID = procID;
    win.refCon = refCon;
    win.needsUpdate = true;
    windows_.push_back(win);

    HLEDialog dlg;
    dlg.ptr = dlgPtr;
    dlg.bounds = bounds;
    dlg.procID = procID;
    dlg.title = title;
    dlg.visible = visible;
    dlg.itemsHandle = itemsHandle;
    if (rawDitl && !rawDitl->empty()) {
        parseDitlItems(dlg, rawDitl->data(), rawDitl->size());
    } else if (itemsHandle) {
        uint32_t sz = mem_.getHandleSize(itemsHandle);
        uint32_t dp = mem_.derefHandle(itemsHandle);
        if (dp && sz >= 2 && sz <= 65536) {
            std::vector<uint8_t> buf(sz);
            mem_.readBytes(dp, buf.data(), sz);
            parseDitlItems(dlg, buf.data(), buf.size());
        }
    }
    dialogs_.push_back(std::move(dlg));
    currentPort_ = dlgPtr;
    if (visible) drawDialog(dlgPtr);
    return dlgPtr;
}

void Toolbox::drawDialog(uint32_t dlgPtr) {
    HLEDialog* dlg = findDialogByPtr(dlgPtr);
    if (!dlg || !dlg->visible) return;
    PortSurface savedSurf = qd_.targetSurface();
    qd_.clearTargetSurface();
    GrafState saved = qd_.state();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    qd_.setForeColor({0, 0, 0});
    qd_.setBackColor({255, 255, 255});

    const MacRect& r = dlg->bounds;
    // Drop shadow + classic modal dialog double border
    qd_.fillRect({static_cast<int16_t>(r.top + 3), r.right,
                  static_cast<int16_t>(r.bottom + 3), static_cast<int16_t>(r.right + 3)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({r.bottom, static_cast<int16_t>(r.left + 3),
                  static_cast<int16_t>(r.bottom + 3), static_cast<int16_t>(r.right + 3)}, QuickDraw::PAT_BLACK);
    qd_.fillRect(r, QuickDraw::PAT_WHITE);
    qd_.frameRect(r);
    if (dlg->procID == 1) {
        qd_.frameRect({static_cast<int16_t>(r.top + 3), static_cast<int16_t>(r.left + 3),
                       static_cast<int16_t>(r.bottom - 3), static_cast<int16_t>(r.right - 3)});
    }
    // Clip all dialog items to the dialog content rect (exact Mac Dialog Manager clipping:
    // hides intentionally off-screen buttons like DinoPark DLOG 301's hidden "OK" button!)
    qd_.setClipRect(r);

    auto substParams = [&](std::string s) {
        for (int p = 0; p < 4; ++p) {
            std::string tok = "^" + std::to_string(p);
            size_t pos = 0;
            while ((pos = s.find(tok, pos)) != std::string::npos) {
                s.replace(pos, 2, paramText_[p]);
                pos += paramText_[p].size();
            }
        }
        return s;
    };

    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;

    for (size_t i = 0; i < dlg->items.size(); ++i) {
        const auto& it = dlg->items[i];
        if (it.hidden) continue;
        MacRect gr = {
            static_cast<int16_t>(r.top + it.box.top),
            static_cast<int16_t>(r.left + it.box.left),
            static_cast<int16_t>(r.top + it.box.bottom),
            static_cast<int16_t>(r.left + it.box.right)
        };
        int baseType = it.itemType & 0x7F;
        const HLEControl* ctl = nullptr;
        if (it.handle && (baseType == 4 || baseType == 5 || baseType == 6 || baseType == 7)) {
            for (const auto& c : controls_) {
                if (c.handle == it.handle) { ctl = &c; break; }
            }
        }
        int effType = baseType;
        if (baseType == 7 && ctl) {
            effType = (ctl->procID == 1) ? 5 : (ctl->procID == 2 ? 6 : 4);
        }
        if (effType == 4) { // Push button
            std::string lbl = it.text.empty() ? (ctl && !ctl->title.empty() ? ctl->title : "OK") : it.text;
            qd_.drawButton(gr, lbl, i == 0);
        } else if (effType == 5 || effType == 6) { // CheckBox / RadioButton
            MacRect cb = {static_cast<int16_t>(gr.top + 2), gr.left,
                          static_cast<int16_t>(gr.top + 14), static_cast<int16_t>(gr.left + 12)};
            if (effType == 5) {
                qd_.frameRect(cb);
                if (ctl && ctl->value != 0) {
                    qd_.moveTo(static_cast<int16_t>(cb.left + 1), static_cast<int16_t>(cb.top + 1));
                    qd_.lineTo(static_cast<int16_t>(cb.right - 2), static_cast<int16_t>(cb.bottom - 2));
                    qd_.moveTo(static_cast<int16_t>(cb.right - 2), static_cast<int16_t>(cb.top + 1));
                    qd_.lineTo(static_cast<int16_t>(cb.left + 1), static_cast<int16_t>(cb.bottom - 2));
                }
            } else {
                qd_.frameOval(cb);
                if (ctl && ctl->value != 0) {
                    qd_.fillOval({static_cast<int16_t>(cb.top + 3), static_cast<int16_t>(cb.left + 3),
                                  static_cast<int16_t>(cb.bottom - 3), static_cast<int16_t>(cb.right - 3)},
                                 QuickDraw::PAT_BLACK);
                }
            }
            qd_.drawStringAt(static_cast<int16_t>(gr.left + 18), static_cast<int16_t>(gr.top + 12), it.text);
        } else if (effType == 32 && it.handle) { // ICON
            uint32_t ip = mem_.derefHandle(it.handle);
            if (ip && mem_.getHandleSize(it.handle) >= 128) {
                uint8_t iconBits[128];
                mem_.readBytes(ip, iconBits, 128);
                qd_.drawIcon32(iconBits, nullptr, gr.left, gr.top, false);
            }
        } else if (effType == 64 && it.handle) { // PICT item in DITL!
            PictDecoder::drawPicture(mem_, qd_, colorQD_, screenPort_, it.handle, gr);
        } else if (effType == 8 || effType == 16) { // StaticText / EditText
            if (baseType == 16) qd_.frameRect(gr);
            std::string txt = substParams(it.text);
            int maxW = std::max(24, gr.width() - 4);
            int curY = gr.top + 12;
            size_t p = 0;
            while (p < txt.size() && curY <= gr.bottom + 4) {
                size_t lineEnd = p;
                size_t lastSpace = std::string::npos;
                while (lineEnd < txt.size() && txt[lineEnd] != '\r' && txt[lineEnd] != '\n') {
                    if (txt[lineEnd] == ' ') lastSpace = lineEnd;
                    std::string cand = txt.substr(p, lineEnd - p + 1);
                    if (BitmapFonts::stringWidth(FONT_CHICAGO, cand) > maxW && lineEnd > p) {
                        if (lastSpace != std::string::npos && lastSpace > p) lineEnd = lastSpace;
                        break;
                    }
                    ++lineEnd;
                }
                qd_.drawStringAt(static_cast<int16_t>(gr.left + 2), static_cast<int16_t>(curY),
                                 txt.substr(p, lineEnd - p));
                p = lineEnd;
                while (p < txt.size() && (txt[p] == ' ' || txt[p] == '\r' || txt[p] == '\n')) ++p;
                curY += 14;
            }
        } else if (baseType == 0 && it.handle != 0) {
            // Execute real 68k Pascal userItem draw proc: procedure MyItem(theWindow: WindowPtr; itemNo: Integer)
            uint32_t procAddr = it.handle & 0x00FFFFFFu;
            if (procAddr >= 0x000400u && procAddr < RAM_SIZE) {
                qd_.state() = saved;
                qd_.setTargetSurface(savedSurf);
                callUserItemProc(procAddr, dlg->ptr, static_cast<int16_t>(i + 1));
                qd_.clearTargetSurface();
                qd_.setClipRect(r);
                qd_.setOrigin(0, 0);
                qd_.penNormal();
                qd_.setForeColor({0, 0, 0});
                qd_.setBackColor({255, 255, 255});
            }
        }
    }
    // Render any List Manager (Pack0) lists belonging to this dialog
    for (auto& lst : lists_) {
        if ((lst.windowPtr & 0x00FFFFFFu) == (dlg->ptr & 0x00FFFFFFu)) {
            drawList(lst);
        }
    }
    qd_.resetClip();
    qd_.drawDesktopCorners();
    qd_.state() = saved;
    qd_.setTargetSurface(savedSurf);
}

bool Toolbox::handleControlDialogTrap(uint16_t op) {
    switch (op) {
        case 0xA97B: // _InitDialogs(resumeProc)
            cpu_.pop32();
            return true;
        case 0xA97C: { // _GetNewDialog(dialogID, dStorage, behind) -> DialogPtr
            cpu_.pop32(); // behind
            uint32_t dStorage = cpu_.pop32();
            int16_t dlgID = static_cast<int16_t>(cpu_.pop16());
            MacRect bounds = {80, 96, 220, 416};
            int16_t procID = 1;
            bool visible = true;
            bool goAway = false;
            uint32_t refCon = 0;
            int16_t itemsID = dlgID;
            std::string title;
            // Read from live RAM resource handle FIRST so apps that center dialogs by mutating
            // (**dlogH).boundsRect via _OffsetRect before _GetNewDialog (e.g. DinoPark Tycoon!) work!
            std::vector<uint8_t> dlogBytes;
            if (uint32_t dh = loadResourceHandle(fourCC("DLOG"), dlgID)) {
                uint32_t dp = mem_.derefHandle(dh);
                uint32_t dsz = mem_.getHandleSize(dh);
                if (dp && dsz >= 20) {
                    dlogBytes.resize(dsz);
                    mem_.readBytes(dp, dlogBytes.data(), dsz);
                }
            } else if (const ResourceEntry* res = findAppResource(fourCC("DLOG"), dlgID); res && res->data.size() >= 20) {
                dlogBytes = res->data;
            }
            if (dlogBytes.size() >= 20) {
                auto rd16 = [&](size_t o) -> int16_t {
                    return static_cast<int16_t>((static_cast<uint16_t>(dlogBytes[o]) << 8) | dlogBytes[o + 1]);
                };
                auto rd32 = [&](size_t o) -> uint32_t {
                    return (static_cast<uint32_t>(dlogBytes[o]) << 24) | (static_cast<uint32_t>(dlogBytes[o+1]) << 16) |
                           (static_cast<uint32_t>(dlogBytes[o+2]) << 8) | dlogBytes[o+3];
                };
                bounds = {rd16(0), rd16(2), rd16(4), rd16(6)};
                procID = rd16(8);
                visible = dlogBytes[10] != 0;
                goAway = dlogBytes[12] != 0;
                refCon = rd32(14);
                itemsID = rd16(18);
                if (dlogBytes.size() > 20) {
                    uint8_t tlen = dlogBytes[20];
                    if (21u + tlen <= dlogBytes.size()) {
                        title.assign(reinterpret_cast<const char*>(&dlogBytes[21]), tlen);
                    }
                    // System 7 DLOG auto-positioning word (word-aligned after title)
                    size_t posOff = (21u + tlen + 1u) & ~1u;
                    bool shouldCenter = false;
                    if (posOff + 2 <= dlogBytes.size()) {
                        uint16_t autoPos = static_cast<uint16_t>((dlogBytes[posOff] << 8) | dlogBytes[posOff + 1]);
                        if (autoPos == 0x280A || autoPos == 0x300A || autoPos == 0xA80A ||
                            autoPos == 0xB00A || autoPos == 0x680A || autoPos == 0x700A) {
                            shouldCenter = true;
                        }
                    }
                    if (!shouldCenter && bounds.top == 0 && bounds.left == 0 && bounds.width() > 0 && bounds.height() > 0) {
                        shouldCenter = true;
                    }
                    if (shouldCenter) {
                        int16_t dw = bounds.width(), dh = bounds.height();
                        int16_t sw = static_cast<int16_t>(mem_.screenWidth());
                        int16_t sh = static_cast<int16_t>(mem_.screenHeight());
                        int16_t nl = static_cast<int16_t>(std::max(8, (sw - dw) / 2));
                        int16_t nt = static_cast<int16_t>(std::max(28, (sh - dh) / 2));
                        bounds = {nt, nl, static_cast<int16_t>(nt + dh), static_cast<int16_t>(nl + dw)};
                    }
                }
            }
            const ResourceEntry* ditlRes = findAppResource(fourCC("DITL"), itemsID);
            uint32_t itemsH = loadResourceHandle(fourCC("DITL"), itemsID);
            uint32_t dlgPtr = createDialogInternal(dStorage, bounds, title, visible, procID, goAway,
                                                   refCon, itemsH, ditlRes ? &ditlRes->data : nullptr);
            mem_.write32(cpu_.a[7], dlgPtr);
            return true;
        }
        case 0xA97D: // _NewDialog(dStorage, boundsRect, title, visible, procID, behind, goAwayFlag, refCon, items) -> DialogPtr
        case 0xAA4B: { // _NewCDialog
            uint32_t itemsH   = cpu_.pop32();
            uint32_t refCon   = cpu_.pop32();
            bool goAway       = (cpu_.pop16() & 0xFF00) != 0;
            cpu_.pop32(); // behind
            int16_t procID    = static_cast<int16_t>(cpu_.pop16());
            bool visible      = (cpu_.pop16() & 0xFF00) != 0;
            uint32_t titlePtr = cpu_.pop32();
            uint32_t rectPtr  = cpu_.pop32();
            uint32_t dStorage = cpu_.pop32();
            MacRect bounds = rectPtr ? mem_.readRect(rectPtr) : MacRect{80, 96, 220, 416};
            std::string title = titlePtr ? mem_.readPString(titlePtr) : "";
            uint32_t dlgPtr = createDialogInternal(dStorage, bounds, title, visible, procID, goAway, refCon, itemsH, nullptr);
            mem_.write32(cpu_.a[7], dlgPtr);
            return true;
        }
        case 0xA982: // _CloseDialog(theDialog)
        case 0xA983: { // _DisposDialog(theDialog)
            uint32_t dlgPtr = cpu_.pop32() & 0x00FFFFFFu;
            dialogs_.erase(std::remove_if(dialogs_.begin(), dialogs_.end(),
                                          [dlgPtr](const HLEDialog& d) { return d.ptr == dlgPtr; }),
                           dialogs_.end());
            windows_.erase(std::remove_if(windows_.begin(), windows_.end(),
                                          [dlgPtr](const HLEWindow& w) { return w.ptr == dlgPtr; }),
                           windows_.end());
            if (op == 0xA983 && dlgPtr) mem_.disposePtr(dlgPtr);
            if (currentPort_ == dlgPtr) currentPort_ = frontWindow() ? frontWindow()->ptr : screenPort_;
            redrawDesktopAndWindows();
            return true;
        }
        case 0xA991: { // _ModalDialog(filterProc, VAR itemHit)
            HLEDialog* dlg = dialogs_.empty() ? nullptr : &dialogs_.back();
            if (dlg) {
                dlg->visible = true;
                if (auto* w = findWindowByPtr(dlg->ptr)) {
                    w->visible = true;
                    dlg->bounds = w->contentRect;
                }
                // Draw at most ONCE per dialog/tick instead of 4096x/frame!
                if (dlg->ptr != lastModalDialogPtr_ || ticks_ != lastModalDrawTick_) {
                    drawDialog(dlg->ptr);
                    lastModalDialogPtr_ = dlg->ptr;
                    lastModalDrawTick_ = ticks_;
                }
            }
            // Wait non-blockingly for user click or Return/Enter/Esc so the user can read & interact with the dialog!
            int16_t hitItem = 0;
            while (!events_.empty()) {
                MacEvent ev = events_.front();
                events_.pop_front();
                if (ev.what == MacEventWhat::keyDown) {
                    uint8_t ch = static_cast<uint8_t>(ev.message & 0xFF);
                    if (ch == '\r' || ch == '\n' || ch == 0x03) { hitItem = 1; break; }
                    if (ch == 0x1B) { hitItem = (dlg && dlg->items.size() >= 2) ? 2 : 1; break; }
                } else if (ev.what == MacEventWhat::mouseDown) {
                    if (dlg) {
                        int lx = ev.where.h - dlg->bounds.left;
                        int ly = ev.where.v - dlg->bounds.top;
                        // Hit-test all enabled dialog items (itemDisable bit 0x80 clear) in DITL order
                        bool anyVisibleButton = false;
                        MacRect localBounds = {0, 0, static_cast<int16_t>(dlg->bounds.height()),
                                               static_cast<int16_t>(dlg->bounds.width())};
                        for (size_t i = 0; i < dlg->items.size(); ++i) {
                            const auto& it = dlg->items[i];
                            bool disabled = (it.itemType & 0x80) != 0;
                            int baseType = it.itemType & 0x7F;
                            bool clickable = !disabled || (baseType == 4 || baseType == 5 || baseType == 6 || baseType == 7);
                            if (!it.hidden && (baseType == 4 || baseType == 5 || baseType == 6 || baseType == 7) &&
                                it.box.left < localBounds.right && it.box.right > localBounds.left &&
                                it.box.top < localBounds.bottom && it.box.bottom > localBounds.top) {
                                anyVisibleButton = true;
                            }
                            if (!it.hidden && clickable && it.box.contains(lx, ly)) {
                                hitItem = static_cast<int16_t>(i + 1);
                                break;
                            }
                        }
                        // Dismiss-on-click dialogs with off-screen hidden OK button (e.g. DinoPark DLOG 301 "Click Here!")
                        if (hitItem == 0 && !anyVisibleButton && dlg->bounds.contains(ev.where.h, ev.where.v)) {
                            hitItem = 1;
                        }
                    } else {
                        hitItem = 1;
                    }
                    if (hitItem > 0) break;
                }
            }
            if (hitItem == 0) {
                // No user click/key yet: rewind PC to re-enter _ModalDialog on next 60Hz frame and yield cleanly!
                cpu_.pc = (cpu_.pc - 2) & 0x00FFFFFFu;
                idleYieldFrame_ = true;
                cpu_.requestYield();
                return true;
            }
            lastModalDialogPtr_ = 0;
            uint32_t itemHitPtr = cpu_.pop32();
            cpu_.pop32(); // filterProc
            if (itemHitPtr) mem_.write16(itemHitPtr, static_cast<uint16_t>(hitItem));
            return true;
        }
        case 0xA978: { // _UpdtDialog(theDialog, updateRgn)
            cpu_.pop32();
            uint32_t dlgPtr = cpu_.pop32();
            drawDialog(dlgPtr);
            return true;
        }
        case 0xA979: // _CouldDialog
        case 0xA97A: // _FreeDialog
        case 0xA989: // _CouldAlert
        case 0xA98A: { cpu_.pop16(); return true; } // _FreeAlert
        case 0xA98C: { cpu_.pop32(); return true; } // _ErrorSound(soundProc)
        case 0xA984: { // _FindDItem(theDialog, thePt) -> int16 (-1 = none)
            cpu_.pop32(); cpu_.pop32();
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(-1));
            return true;
        }
        case 0xA98B: { // _ParamText(p0, p1, p2, p3)
            uint32_t p3 = cpu_.pop32();
            uint32_t p2 = cpu_.pop32();
            uint32_t p1 = cpu_.pop32();
            uint32_t p0 = cpu_.pop32();
            paramText_[0] = p0 ? mem_.readPString(p0) : "";
            paramText_[1] = p1 ? mem_.readPString(p1) : "";
            paramText_[2] = p2 ? mem_.readPString(p2) : "";
            paramText_[3] = p3 ? mem_.readPString(p3) : "";
            return true;
        }
        case 0xA985: // _Alert
        case 0xA986: // _StopAlert
        case 0xA987: // _NoteAlert
        case 0xA988: { // _CautionAlert
            if (!alertTrack_.active) {
                int16_t alertID = static_cast<int16_t>(mem_.read16(cpu_.a[7] + 4));
                MacRect bounds = {80, 96, 196, 416};
                std::vector<HLEDialogItem> items;
                int16_t ditlID = alertID;

                uint32_t alrtH = loadResourceHandle(fourCC("ALRT"), alertID);
                if (alrtH) {
                    uint32_t ap = mem_.derefHandle(alrtH);
                    uint32_t asz = mem_.getHandleSize(alrtH);
                    if (ap && asz >= 10) {
                        bounds = mem_.readRect(ap);
                        ditlID = static_cast<int16_t>(mem_.read16(ap + 8));
                    }
                } else if (const ResourceEntry* ar = findAppResource(fourCC("ALRT"), alertID); ar && ar->data.size() >= 10) {
                    auto rd16 = [&](size_t o) -> int16_t {
                        return static_cast<int16_t>((static_cast<uint16_t>(ar->data[o]) << 8) | ar->data[o + 1]);
                    };
                    bounds = {rd16(0), rd16(2), rd16(4), rd16(6)};
                    ditlID = rd16(8);
                }

                // Clamp alert cleanly inside screen if malformed
                int16_t sw = static_cast<int16_t>(mem_.screenWidth());
                int16_t sh = static_cast<int16_t>(mem_.screenHeight());
                if (bounds.empty() || bounds.width() < 80 || bounds.height() < 50) {
                    int16_t aw = 320, ah = 116;
                    int16_t al = static_cast<int16_t>(std::max<int>(16, (sw - aw) / 2));
                    int16_t at = static_cast<int16_t>(std::max<int>(36, (sh - ah) / 3));
                    bounds = {at, al, static_cast<int16_t>(at + ah), static_cast<int16_t>(al + aw)};
                }

                // Parse DITL if present; otherwise create a default OK + ParamText layout
                uint32_t ditlH = loadResourceHandle(fourCC("DITL"), ditlID);
                if (ditlH) {
                    uint32_t dp = mem_.derefHandle(ditlH);
                    uint32_t dsz = mem_.getHandleSize(ditlH);
                    if (dp && dsz >= 2) {
                        std::vector<uint8_t> buf(dsz);
                        mem_.readBytes(dp, buf.data(), dsz);
                        HLEDialog tmpDlg;
                        parseDitlItems(tmpDlg, buf.data(), buf.size());
                        items = std::move(tmpDlg.items);
                    }
                } else if (const ResourceEntry* dr = findAppResource(fourCC("DITL"), ditlID); dr && dr->data.size() >= 2) {
                    HLEDialog tmpDlg;
                    parseDitlItems(tmpDlg, dr->data.data(), dr->data.size());
                    items = std::move(tmpDlg.items);
                }
                if (items.empty()) {
                    HLEDialogItem okBtn;
                    okBtn.itemType = 4;
                    okBtn.box = {static_cast<int16_t>(bounds.height() - 32), static_cast<int16_t>(bounds.width() - 82),
                                 static_cast<int16_t>(bounds.height() - 12), static_cast<int16_t>(bounds.width() - 14)};
                    okBtn.text = "OK";
                    items.push_back(okBtn);
                    HLEDialogItem msg;
                    msg.itemType = 8;
                    msg.box = {14, 62, static_cast<int16_t>(bounds.height() - 40), static_cast<int16_t>(bounds.width() - 14)};
                    msg.text = paramText_[0].empty() ? "Alert" : "^0 ^1";
                    items.push_back(msg);
                }

                beepPending_ = true;
                drawAlertBox(op, bounds, items);

                if (!isInteractiveModal()) {
                    cpu_.pop32(); // filterProc
                    cpu_.pop16(); // alertID
                    mem_.write16(cpu_.a[7], 1); // Default OK item in headless mode
                    return true;
                }

                alertTrack_ = {};
                alertTrack_.active = true;
                alertTrack_.trapOp = op;
                alertTrack_.alertID = alertID;
                alertTrack_.bounds = bounds;
                alertTrack_.items = std::move(items);
                alertTrack_.drawn = true;
            }

            int16_t hitItem = 0;
            while (!events_.empty()) {
                MacEvent ev = events_.front();
                events_.pop_front();
                if (ev.what == MacEventWhat::keyDown) {
                    uint8_t ch = static_cast<uint8_t>(ev.message & 0xFFu);
                    if (ch == '\r' || ch == '\n' || ch == 0x03) { hitItem = 1; break; }
                    if (ch == 0x1B) { hitItem = (alertTrack_.items.size() >= 2 && (alertTrack_.items[1].itemType & 0x7F) == 4) ? 2 : 1; break; }
                } else if (ev.what == MacEventWhat::mouseDown) {
                    int lx = ev.where.h - alertTrack_.bounds.left;
                    int ly = ev.where.v - alertTrack_.bounds.top;
                    for (size_t i = 0; i < alertTrack_.items.size(); ++i) {
                        const auto& it = alertTrack_.items[i];
                        int bt = it.itemType & 0x7F;
                        if (!it.hidden && (bt == 4 || bt == 5 || bt == 6 || bt == 7) && it.box.contains(lx, ly)) {
                            hitItem = static_cast<int16_t>(i + 1);
                            break;
                        }
                    }
                    if (hitItem > 0) break;
                }
            }

            if (hitItem == 0) {
                cpu_.pc = (cpu_.pc - 2) & 0x00FFFFFFu;
                idleYieldFrame_ = true;
                cpu_.requestYield();
                return true;
            }

            alertTrack_.active = false;
            redrawDesktopAndWindows();
            cpu_.pop32(); // filterProc
            cpu_.pop16(); // alertID
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(hitItem));
            return true;
        }
        // Control Manager
        case 0xA954: { // _NewControl(theWindow, boundsRect, title, visible, value, min, max, procID, refCon) -> ControlHandle
            uint32_t refCon = cpu_.pop32();
            int16_t procID  = static_cast<int16_t>(cpu_.pop16());
            int16_t maxV    = static_cast<int16_t>(cpu_.pop16());
            int16_t minV    = static_cast<int16_t>(cpu_.pop16());
            int16_t val     = static_cast<int16_t>(cpu_.pop16());
            bool vis        = (cpu_.pop16() & 0xFF00) != 0;
            uint32_t titleP = cpu_.pop32();
            uint32_t rectP  = cpu_.pop32();
            uint32_t winP   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t h = mem_.newHandle(40 + 256, true);
            HLEControl c;
            c.handle = h; c.windowPtr = winP; c.visible = vis;
            c.value = val; c.minVal = minV; c.maxVal = maxV; c.procID = procID; c.refCon = refCon;
            if (rectP) c.rect = mem_.readRect(rectP);
            if (titleP) c.title = mem_.readPString(titleP);
            if (procID >= 16) {
                int16_t cdefID = static_cast<int16_t>((procID >> 4) & 0x0FFFu);
                c.defProcHandle = loadResourceHandle(fourCC("CDEF"), cdefID);
            }
            if (h) {
                uint32_t p = mem_.derefHandle(h);
                if (p) {
                    uint32_t oldHead = winP ? mem_.read32(winP + 140) : 0;
                    mem_.write32(p + 0, oldHead);
                    if (winP) mem_.write32(winP + 140, h);
                    if (c.defProcHandle) {
                        uint32_t taggedDef = (static_cast<uint32_t>(procID & 0x0F) << 24) | (c.defProcHandle & 0x00FFFFFFu);
                        mem_.write32(p + 24, taggedDef);
                    }
                }
            }
            syncControlRecordToRam(c);
            controls_.push_back(c);
            if (controls_.back().defProcHandle) {
                callControlDefProc(controls_.back(), 3 /*initCntl*/, 0);
                syncControlRecordFromRam(controls_.back());
            }
            if (controls_.back().visible) drawControl(controls_.back());
            mem_.write32(cpu_.a[7], h);
            return true;
        }
        case 0xA9BE: { // _GetNewControl(controlID, owner) -> ControlHandle
            uint32_t winP = cpu_.pop32() & 0x00FFFFFFu;
            int16_t ctlID = static_cast<int16_t>(cpu_.pop16());
            uint32_t h = mem_.newHandle(40 + 256, true);
            HLEControl c;
            c.handle = h;
            c.windowPtr = winP;
            if (const ResourceEntry* cr = findAppResource(fourCC("CNTL"), ctlID); cr && cr->data.size() >= 23) {
                auto rd16 = [&](size_t o) -> int16_t {
                    return static_cast<int16_t>((static_cast<uint16_t>(cr->data[o]) << 8) | cr->data[o + 1]);
                };
                c.rect = {rd16(0), rd16(2), rd16(4), rd16(6)};
                c.value = rd16(8);
                c.visible = (cr->data[10] != 0);
                c.maxVal = rd16(12);
                c.minVal = rd16(14);
                c.procID = rd16(16);
                c.refCon = (static_cast<uint32_t>(cr->data[18]) << 24) |
                           (static_cast<uint32_t>(cr->data[19]) << 16) |
                           (static_cast<uint32_t>(cr->data[20]) << 8) |
                            static_cast<uint32_t>(cr->data[21]);
                uint8_t tlen = cr->data[22];
                if (23u + tlen <= cr->data.size()) {
                    c.title.assign(reinterpret_cast<const char*>(&cr->data[23]), tlen);
                }
            }
            if (c.procID >= 16) {
                int16_t cdefID = static_cast<int16_t>((c.procID >> 4) & 0x0FFFu);
                c.defProcHandle = loadResourceHandle(fourCC("CDEF"), cdefID);
            }
            if (h) {
                uint32_t p = mem_.derefHandle(h);
                if (p) {
                    uint32_t oldHead = winP ? mem_.read32(winP + 140) : 0;
                    mem_.write32(p + 0, oldHead);
                    if (winP) mem_.write32(winP + 140, h);
                    if (c.defProcHandle) {
                        uint32_t taggedDef = (static_cast<uint32_t>(c.procID & 0x0F) << 24) | (c.defProcHandle & 0x00FFFFFFu);
                        mem_.write32(p + 24, taggedDef);
                    }
                }
            }
            syncControlRecordToRam(c);
            controls_.push_back(c);
            if (controls_.back().defProcHandle) {
                callControlDefProc(controls_.back(), 3 /*initCntl*/, 0);
                syncControlRecordFromRam(controls_.back());
            }
            if (controls_.back().visible) drawControl(controls_.back());
            mem_.write32(cpu_.a[7], h);
            return true;
        }
        case 0xA955: { // _DisposControl(theControl)
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& c : controls_) {
                if (c.handle == h && c.defProcHandle) {
                    callControlDefProc(c, 4 /*dispCntl*/, 0);
                    break;
                }
            }
            controls_.erase(std::remove_if(controls_.begin(), controls_.end(),
                                           [h](const HLEControl& c) { return c.handle == h; }),
                            controls_.end());
            if (h) mem_.disposeHandle(h);
            return true;
        }
        case 0xA956: { // _KillControls(theWindow)
            uint32_t w = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& c : controls_) {
                if ((c.windowPtr & 0x00FFFFFFu) == w && c.defProcHandle) {
                    callControlDefProc(c, 4 /*dispCntl*/, 0);
                }
            }
            controls_.erase(std::remove_if(controls_.begin(), controls_.end(),
                                           [w](const HLEControl& c) { return (c.windowPtr & 0x00FFFFFFu) == w; }),
                            controls_.end());
            if (w) mem_.write32(w + 140, 0);
            return true;
        }
        case 0xA953: { // _UpdtControl(theWindow, updateRgn)
            cpu_.pop32(); // updateRgn
            uint32_t winP = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& c : controls_) {
                if ((c.windowPtr & 0x00FFFFFFu) == winP && c.visible) drawControl(c);
            }
            return true;
        }
        case 0xA96D: { // _Draw1Control(theControl)
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& c : controls_) {
                if (c.handle == h && c.visible) { drawControl(c); break; }
            }
            return true;
        }
        case 0xA95A: { // _GetCRefCon(theControl) -> long
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t rc = 0;
            for (auto& c : controls_) if (c.handle == h) { syncControlRecordFromRam(c); rc = c.refCon; break; }
            mem_.write32(cpu_.a[7], rc);
            return true;
        }
        case 0xA95B: { // _SetCRefCon(theControl, data)
            uint32_t rc = cpu_.pop32();
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& c : controls_) if (c.handle == h) { c.refCon = rc; syncControlRecordToRam(c); break; }
            return true;
        }
        case 0xA960: { // _GetCtlValue(theControl) -> int16
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            int16_t v = 0;
            for (auto& c : controls_) if (c.handle == h) { syncControlRecordFromRam(c); v = c.value; break; }
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(v));
            return true;
        }
        case 0xA963: { // _SetCtlValue(theControl, theValue)
            int16_t v = static_cast<int16_t>(cpu_.pop16());
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& c : controls_) {
                if (c.handle == h) {
                    syncControlRecordFromRam(c);
                    c.value = v;
                    syncControlRecordToRam(c);
                    if (c.visible) drawControl(c);
                    break;
                }
            }
            return true;
        }
        case 0xA966: { // _TestControl(theControl, thePt) -> int16
            uint32_t ptVal = cpu_.pop32();
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            int16_t lv = static_cast<int16_t>((ptVal >> 16) & 0xFFFF);
            int16_t lh = static_cast<int16_t>(ptVal & 0xFFFF);
            int16_t part = 0;
            for (auto& c : controls_) {
                if (c.handle == h) {
                    syncControlRecordFromRam(c);
                    if (!c.visible || c.hilite >= 254) break;
                    if (c.defProcHandle) {
                        bool okCdef = false;
                        part = static_cast<int16_t>(callControlDefProc(c, 1 /*testCntl*/, ptVal, &okCdef));
                        if (!okCdef) part = hitTestControlPart(c, lh, lv);
                    } else {
                        part = hitTestControlPart(c, lh, lv);
                    }
                    break;
                }
            }
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(part));
            return true;
        }
        case 0xA967: { cpu_.pop16(); cpu_.pop32(); cpu_.pop32(); cpu_.pop32(); cpu_.pop32(); return true; } // _DragControl
        case 0xA968: { // _TrackControl(theControl, startPt, actionProc) -> int16
            auto findCtrl = [&](uint32_t handle) -> HLEControl* {
                for (auto& c : controls_) {
                    if (c.handle == handle) return &c;
                }
                return nullptr;
            };
            auto globalToCtrlLocal = [&](const HLEControl& c, MacPoint gPt) -> MacPoint {
                HLEWindow* w = findWindowByPtr(c.windowPtr);
                if (!w) return gPt;
                MacRect pr = mem_.readRect(w->ptr + 16);
                return {
                    static_cast<int16_t>(gPt.v - w->contentRect.top + pr.top),
                    static_cast<int16_t>(gPt.h - w->contentRect.left + pr.left)
                };
            };
            auto computeThumbValue = [&](const HLEControl& c, MacPoint localPt) -> int16_t {
                int maxS = std::max(0, static_cast<int>(c.maxVal) - static_cast<int>(c.minVal));
                if (maxS <= 0) return c.minVal;
                int pageSz = std::max(1, maxS / 4);
                if (ctrlTrack_.isHoriz) {
                    int midY = (c.rect.top + c.rect.bottom) / 2;
                    if (std::abs(static_cast<int>(localPt.v) - midY) > 64) return ctrlTrack_.origValue;
                    int w = c.rect.width();
                    int arrowW = std::min(16, std::max(8, w / 3));
                    int trackL = c.rect.left + arrowW;
                    int trackW = std::max(0, (c.rect.right - arrowW) - trackL);
                    int64_t totalW = std::max<int64_t>(1, static_cast<int64_t>(pageSz) + maxS);
                    int maxThumbW = std::min(trackW, std::max(16, trackW - 2));
                    int thumbW = static_cast<int>(std::clamp<int64_t>((static_cast<int64_t>(trackW) * std::max(16, pageSz)) / totalW,
                                                                      16, maxThumbW));
                    int thumbRange = std::max(0, trackW - thumbW);
                    if (thumbRange <= 0) return c.minVal;
                    int desiredL = static_cast<int>(localPt.h) - static_cast<int>(ctrlTrack_.thumbOffset);
                    int clamped = std::clamp(desiredL - trackL, 0, thumbRange);
                    int val = static_cast<int>(c.minVal) + (clamped * maxS + thumbRange / 2) / thumbRange;
                    return static_cast<int16_t>(std::clamp<int>(val, c.minVal, c.maxVal));
                } else {
                    int midX = (c.rect.left + c.rect.right) / 2;
                    if (std::abs(static_cast<int>(localPt.h) - midX) > 64) return ctrlTrack_.origValue;
                    int pos = std::clamp(static_cast<int>(c.value) - static_cast<int>(c.minVal), 0, maxS);
                    auto g = QuickDraw::computeVScrollBar(c.rect, pos, maxS, pageSz);
                    if (g.thumbRange <= 0) return c.minVal;
                    int desiredT = static_cast<int>(localPt.v) - static_cast<int>(ctrlTrack_.thumbOffset);
                    int clamped = std::clamp(desiredT - g.track.top, 0, g.thumbRange);
                    int val = static_cast<int>(c.minVal) + (clamped * maxS + g.thumbRange / 2) / g.thumbRange;
                    return static_cast<int16_t>(std::clamp<int>(val, c.minVal, c.maxVal));
                }
            };

            if (!ctrlTrack_.active) {
                uint32_t actArg = mem_.read32(cpu_.a[7] + 0);
                uint32_t ptVal  = mem_.read32(cpu_.a[7] + 4);
                uint32_t h      = mem_.read32(cpu_.a[7] + 8) & 0x00FFFFFFu;
                int16_t lv = static_cast<int16_t>((ptVal >> 16) & 0xFFFF);
                int16_t lh = static_cast<int16_t>(ptVal & 0xFFFF);

                HLEControl* c = findCtrl(h);
                if (!c) {
                    cpu_.pop32(); cpu_.pop32(); cpu_.pop32();
                    mem_.write16(cpu_.a[7], 0);
                    return true;
                }
                syncControlRecordFromRam(*c);
                if (!c->visible || c->hilite >= 254) {
                    cpu_.pop32(); cpu_.pop32(); cpu_.pop32();
                    mem_.write16(cpu_.a[7], 0);
                    return true;
                }

                int16_t startPart = 0;
                if (c->defProcHandle) {
                    bool okCdef = false;
                    startPart = static_cast<int16_t>(callControlDefProc(*c, 1 /*testCntl*/, ptVal, &okCdef));
                    if (!okCdef) startPart = hitTestControlPart(*c, lh, lv);
                } else {
                    startPart = hitTestControlPart(*c, lh, lv);
                }
                if (startPart == 0) {
                    cpu_.pop32(); cpu_.pop32(); cpu_.pop32();
                    mem_.write16(cpu_.a[7], 0);
                    return true;
                }

                uint32_t effAct = (actArg == 0xFFFFFFFFu) ? (c->actionProc & 0x00FFFFFFu) : (actArg & 0x00FFFFFFu);
                bool isHoriz = (c->procID == 16 && c->rect.width() > c->rect.height());

                ctrlTrack_ = {};
                ctrlTrack_.active = true;
                ctrlTrack_.handle = h;
                ctrlTrack_.actionProc = effAct;
                ctrlTrack_.startPart = startPart;
                ctrlTrack_.curPart = startPart;
                ctrlTrack_.origValue = c->value;
                ctrlTrack_.startTick = ticks_;
                ctrlTrack_.lastActionTick = ticks_;
                ctrlTrack_.isHoriz = isHoriz;

                if (!c->defProcHandle && c->procID == 16 && startPart == 129) {
                    int maxS = std::max(0, static_cast<int>(c->maxVal) - static_cast<int>(c->minVal));
                    int pos  = std::clamp(static_cast<int>(c->value) - static_cast<int>(c->minVal), 0, maxS);
                    int pageSz = std::max(1, maxS / 4);
                    if (isHoriz) {
                        int w = c->rect.width();
                        int arrowW = std::min(16, std::max(8, w / 3));
                        int trackL = c->rect.left + arrowW;
                        int trackW = std::max(0, (c->rect.right - arrowW) - trackL);
                        int64_t totalW = std::max<int64_t>(1, static_cast<int64_t>(pageSz) + maxS);
                        int maxThumbW = std::min(trackW, std::max(16, trackW - 2));
                        int thumbW = static_cast<int>(std::clamp<int64_t>((static_cast<int64_t>(trackW) * std::max(16, pageSz)) / totalW,
                                                                          16, maxThumbW));
                        int thumbRange = std::max(0, trackW - thumbW);
                        int thumbL = trackL + (maxS > 0 ? (pos * thumbRange) / maxS : 0);
                        ctrlTrack_.thumbOffset = static_cast<int16_t>(lh - thumbL);
                    } else {
                        auto g = QuickDraw::computeVScrollBar(c->rect, pos, maxS, pageSz);
                        ctrlTrack_.thumbOffset = static_cast<int16_t>(lv - g.thumb.top);
                    }
                }

                // Initial highlight & immediate actionProc invocation on press
                c->hilite = static_cast<uint8_t>(startPart & 0xFF);
                syncControlRecordToRam(*c);
                if (c->defProcHandle) {
                    bool okCdef = false;
                    callControlDefProc(*c, 0 /*drawCntl*/, static_cast<uint32_t>(startPart), &okCdef);
                    if (!okCdef) drawControl(*c);
                } else {
                    drawControl(*c);
                }

                if (effAct >= 0x000400u && effAct < RAM_SIZE) {
                    if (startPart == 129) {
                        callControlActionProc(effAct, 0, 0, true);
                    } else if (startPart == 20 || startPart == 21 || startPart == 22 || startPart == 23 || c->defProcHandle) {
                        callControlActionProc(effAct, h, startPart, false);
                    }
                }
            }

            // Consume queued mouseUp/nullEvent while tracking control
            bool done = !mouseBtnDown_;
            while (!events_.empty()) {
                MacEvent ev = events_.front();
                if (ev.what == MacEventWhat::mouseUp) {
                    events_.pop_front();
                    mousePos_ = ev.where;
                    mouseBtnDown_ = false;
                    done = true;
                    break;
                } else if (ev.what == MacEventWhat::nullEvent) {
                    events_.pop_front();
                } else {
                    break;
                }
            }

            HLEControl* c = findCtrl(ctrlTrack_.handle);
            if (!c) {
                ctrlTrack_.active = false;
                cpu_.pop32(); cpu_.pop32(); cpu_.pop32();
                mem_.write16(cpu_.a[7], 0);
                return true;
            }
            syncControlRecordFromRam(*c);
            MacPoint curLocal = globalToCtrlLocal(*c, mousePos_);
            uint32_t curPtVal = (static_cast<uint32_t>(static_cast<uint16_t>(curLocal.v)) << 16) |
                                static_cast<uint16_t>(curLocal.h);

            if (!c->defProcHandle && c->procID == 16 && ctrlTrack_.startPart == 129) {
                // Live smooth scrollbar thumb dragging!
                int16_t newVal = computeThumbValue(*c, curLocal);
                if (newVal != c->value) {
                    c->value = newVal;
                    syncControlRecordToRam(*c);
                    drawControl(*c);
                }
                if (ctrlTrack_.actionProc >= 0x000400u && ctrlTrack_.actionProc < RAM_SIZE && !done) {
                    callControlActionProc(ctrlTrack_.actionProc, 0, 0, true);
                }
                ctrlTrack_.curPart = 129;
            } else {
                int16_t nowPart = 0;
                if (c->defProcHandle) {
                    bool okCdef = false;
                    nowPart = static_cast<int16_t>(callControlDefProc(*c, 1 /*testCntl*/, curPtVal, &okCdef));
                    if (!okCdef) nowPart = hitTestControlPart(*c, curLocal.h, curLocal.v);
                } else {
                    nowPart = hitTestControlPart(*c, curLocal.h, curLocal.v);
                }
                bool stillOnPart = (nowPart == ctrlTrack_.startPart);
                ctrlTrack_.curPart = stillOnPart ? ctrlTrack_.startPart : 0;

                uint8_t wantHilite = stillOnPart ? static_cast<uint8_t>(ctrlTrack_.startPart & 0xFF) : 0;
                if (c->hilite != wantHilite && !done) {
                    c->hilite = wantHilite;
                    syncControlRecordToRam(*c);
                    if (c->defProcHandle) {
                        bool okCdef = false;
                        callControlDefProc(*c, 0 /*drawCntl*/, wantHilite, &okCdef);
                        if (!okCdef) drawControl(*c);
                    } else {
                        drawControl(*c);
                    }
                }

                // Periodic hold-repeat actionProc callback for scroll arrows / page regions!
                if (!done && stillOnPart && ctrlTrack_.actionProc >= 0x000400u && ctrlTrack_.actionProc < RAM_SIZE &&
                    (ctrlTrack_.startPart == 20 || ctrlTrack_.startPart == 21 ||
                     ctrlTrack_.startPart == 22 || ctrlTrack_.startPart == 23 || c->defProcHandle)) {
                    uint32_t elapsed = ticks_ - ctrlTrack_.startTick;
                    if (elapsed >= 10 && (ticks_ - ctrlTrack_.lastActionTick) >= 3) {
                        callControlActionProc(ctrlTrack_.actionProc, ctrlTrack_.handle, ctrlTrack_.startPart, false);
                        ctrlTrack_.lastActionTick = ticks_;
                    }
                }
            }

            if (!done) {
                cpu_.pc = (cpu_.pc - 2) & 0x00FFFFFFu;
                idleYieldFrame_ = true;
                cpu_.requestYield();
                return true;
            }

            // Mouse released: unhighlight control cleanly and return final part code!
            if (auto* cEnd = findCtrl(ctrlTrack_.handle)) {
                syncControlRecordFromRam(*cEnd);
                cEnd->hilite = 0;
                syncControlRecordToRam(*cEnd);
                if (cEnd->defProcHandle) {
                    bool okCdef = false;
                    callControlDefProc(*cEnd, 0 /*drawCntl*/, 0, &okCdef);
                    if (!okCdef) drawControl(*cEnd);
                } else {
                    drawControl(*cEnd);
                }
            }
            int16_t finalPart = ctrlTrack_.curPart;
            ctrlTrack_.active = false;
            cpu_.pop32(); // actionProc
            cpu_.pop32(); // startPt
            cpu_.pop32(); // theControl
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(finalPart));
            return true;
        }
        case 0xA969: { // _DrawControls(theWindow)
            uint32_t winP = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& c : controls_) {
                if ((c.windowPtr & 0x00FFFFFFu) == winP && c.visible) drawControl(c);
            }
            return true;
        }
        case 0xA96A: { // _GetCtlAction(theControl) -> ProcPtr
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t ap = 0;
            for (auto& c : controls_) if (c.handle == h) { syncControlRecordFromRam(c); ap = c.actionProc; break; }
            mem_.write32(cpu_.a[7], ap);
            return true;
        }
        case 0xA96B: { // _SetCtlAction(theControl, actionProc)
            uint32_t ap = cpu_.pop32();
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& c : controls_) if (c.handle == h) { c.actionProc = ap; syncControlRecordToRam(c); break; }
            return true;
        }
        case 0xA96C: { // _FindControl(thePoint, theWindow, VAR theControl) -> int16
            uint32_t ctlOut = cpu_.pop32();
            uint32_t winP   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t ptVal  = cpu_.pop32();
            int16_t lv = static_cast<int16_t>((ptVal >> 16) & 0xFFFF);
            int16_t lh = static_cast<int16_t>(ptVal & 0xFFFF);
            uint32_t hitCtl = 0;
            int16_t hitPart = 0;
            for (auto& c : controls_) {
                if ((c.windowPtr & 0x00FFFFFFu) != winP) continue;
                syncControlRecordFromRam(c);
                if (!c.visible || c.hilite >= 254) continue;
                if (c.defProcHandle) {
                    bool okCdef = false;
                    int16_t p = static_cast<int16_t>(callControlDefProc(c, 1 /*testCntl*/, ptVal, &okCdef));
                    if (!okCdef && c.rect.contains(lh, lv)) p = hitTestControlPart(c, lh, lv);
                    if (p != 0) { hitCtl = c.handle; hitPart = p; break; }
                } else if (c.rect.contains(lh, lv)) {
                    hitCtl = c.handle;
                    hitPart = hitTestControlPart(c, lh, lv);
                    break;
                }
            }
            if (ctlOut) mem_.write32(ctlOut, hitCtl);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(hitPart));
            return true;
        }
        case 0xA957: // _ShowControl(theControl)
        case 0xA958: { // _HideControl(theControl)
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& c : controls_) {
                if (c.handle == h) {
                    syncControlRecordFromRam(c);
                    c.visible = (op == 0xA957);
                    syncControlRecordToRam(c);
                    if (c.visible) drawControl(c);
                    break;
                }
            }
            return true;
        }
        case 0xA959: { // _MoveControl(theControl, h, v)
            int16_t v = static_cast<int16_t>(cpu_.pop16());
            int16_t hPos = static_cast<int16_t>(cpu_.pop16());
            uint32_t ch = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& c : controls_) {
                if (c.handle == ch) {
                    syncControlRecordFromRam(c);
                    int16_t w = static_cast<int16_t>(c.rect.width());
                    int16_t ht = static_cast<int16_t>(c.rect.height());
                    c.rect = {v, hPos, static_cast<int16_t>(v + ht), static_cast<int16_t>(hPos + w)};
                    syncControlRecordToRam(c);
                    if (c.visible) drawControl(c);
                    break;
                }
            }
            return true;
        }
        case 0xA95C: { // _SizeControl(theControl, w, h)
            int16_t ht = static_cast<int16_t>(cpu_.pop16());
            int16_t w = static_cast<int16_t>(cpu_.pop16());
            uint32_t ch = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& c : controls_) {
                if (c.handle == ch) {
                    syncControlRecordFromRam(c);
                    c.rect.right = static_cast<int16_t>(c.rect.left + w);
                    c.rect.bottom = static_cast<int16_t>(c.rect.top + ht);
                    syncControlRecordToRam(c);
                    if (c.visible) drawControl(c);
                    break;
                }
            }
            return true;
        }
        case 0xA95D: { // _HiliteControl(theControl, hiliteState)
            uint8_t hs = static_cast<uint8_t>(cpu_.pop16() & 0xFF);
            uint32_t ch = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& c : controls_) {
                if (c.handle == ch) {
                    syncControlRecordFromRam(c);
                    c.hilite = hs;
                    syncControlRecordToRam(c);
                    if (c.visible) drawControl(c);
                    break;
                }
            }
            return true;
        }
        case 0xA95E: { // _GetCTitle
            uint32_t s = cpu_.pop32(); uint32_t ch = cpu_.pop32() & 0x00FFFFFFu;
            std::string t;
            for (const auto& c : controls_) if (c.handle == ch) { t = c.title; break; }
            if (s) mem_.writePString(s, t);
            return true;
        }
        case 0xA95F: { // _SetCTitle
            uint32_t s = cpu_.pop32(); uint32_t ch = cpu_.pop32() & 0x00FFFFFFu;
            std::string t = s ? mem_.readPString(s) : "";
            for (auto& c : controls_) if (c.handle == ch) { c.title = t; syncControlRecordToRam(c); break; }
            return true;
        }
        case 0xA961: { uint32_t h = cpu_.pop32() & 0x00FFFFFFu; int16_t v = 0; for (const auto& c : controls_) if (c.handle == h) { v = c.minVal; break; } mem_.write16(cpu_.a[7], static_cast<uint16_t>(v)); return true; }
        case 0xA962: { uint32_t h = cpu_.pop32() & 0x00FFFFFFu; int16_t v = 1; for (const auto& c : controls_) if (c.handle == h) { v = c.maxVal; break; } mem_.write16(cpu_.a[7], static_cast<uint16_t>(v)); return true; }
        case 0xA964: { int16_t v = static_cast<int16_t>(cpu_.pop16()); uint32_t h = cpu_.pop32() & 0x00FFFFFFu; for (auto& c : controls_) if (c.handle == h) { c.minVal = v; syncControlRecordToRam(c); break; } return true; }
        case 0xA965: { int16_t v = static_cast<int16_t>(cpu_.pop16()); uint32_t h = cpu_.pop32() & 0x00FFFFFFu; for (auto& c : controls_) if (c.handle == h) { c.maxVal = v; syncControlRecordToRam(c); break; } return true; }
        case 0xA97E: { cpu_.pop16(); cpu_.pop16(); cpu_.pop16(); cpu_.pop32(); return true; } // _SelIText
        case 0xA97F: { cpu_.pop32(); mem_.write16(cpu_.a[7], 0); return true; } // _IsDialogEvent -> false
        case 0xA980: { cpu_.pop32(); cpu_.pop32(); cpu_.pop32(); mem_.write16(cpu_.a[7], 0); return true; } // _DialogSelect -> false
        case 0xA981: { drawDialog(cpu_.pop32()); return true; } // _DrawDialog
        case 0xA98D: { // _GetDItem(theDialog, itemNo, VAR itemType, VAR item, VAR box)
            uint32_t boxPtr   = cpu_.pop32();
            uint32_t itemPtr  = cpu_.pop32();
            uint32_t typePtr  = cpu_.pop32();
            int16_t itemNo    = static_cast<int16_t>(cpu_.pop16());
            uint32_t dlgPtr   = cpu_.pop32();
            HLEDialog* dlg = findDialogByPtr(dlgPtr);
            if (dlg && itemNo >= 1 && itemNo <= static_cast<int16_t>(dlg->items.size())) {
                const auto& it = dlg->items[static_cast<size_t>(itemNo - 1)];
                if (typePtr) mem_.write16(typePtr, static_cast<uint16_t>(it.itemType));
                if (itemPtr) mem_.write32(itemPtr, it.handle);
                if (boxPtr)  mem_.writeRect(boxPtr, it.box);
            } else {
                if (typePtr) mem_.write16(typePtr, 0);
                if (itemPtr) mem_.write32(itemPtr, 0);
                if (boxPtr)  mem_.zeroBytes(boxPtr, 8);
            }
            return true;
        }
        case 0xA98E: { // _SetDItem(theDialog, itemNo, itemType, item, box)
            uint32_t boxPtr  = cpu_.pop32();
            uint32_t itemH   = cpu_.pop32();
            int16_t itype    = static_cast<int16_t>(cpu_.pop16());
            int16_t itemNo   = static_cast<int16_t>(cpu_.pop16());
            uint32_t dlgPtr  = cpu_.pop32();
            HLEDialog* dlg = findDialogByPtr(dlgPtr);
            if (dlg && itemNo >= 1 && itemNo <= static_cast<int16_t>(dlg->items.size())) {
                auto& it = dlg->items[static_cast<size_t>(itemNo - 1)];
                it.itemType = itype;
                it.handle = itemH;
                if (boxPtr) it.box = mem_.readRect(boxPtr);
            }
            return true;
        }
        case 0xA98F: { // _SetIText(item, text)
            uint32_t textPtr = cpu_.pop32();
            uint32_t itemH   = cpu_.pop32() & 0x00FFFFFFu;
            std::string s = textPtr ? mem_.readPString(textPtr) : "";
            for (auto& d : dialogs_) {
                for (auto& it : d.items) {
                    if ((it.handle & 0x00FFFFFFu) == itemH) it.text = s;
                }
            }
            if (itemH && mem_.setHandleSize(itemH, static_cast<uint32_t>(s.size()))) {
                if (!s.empty()) mem_.writeBytes(mem_.derefHandle(itemH), reinterpret_cast<const uint8_t*>(s.data()), s.size());
            }
            return true;
        }
        case 0xA990: { // _GetIText(item, VAR text)
            uint32_t textPtr = cpu_.pop32();
            uint32_t itemH   = cpu_.pop32() & 0x00FFFFFFu;
            std::string s;
            for (const auto& d : dialogs_) {
                for (const auto& it : d.items) {
                    if ((it.handle & 0x00FFFFFFu) == itemH) { s = it.text; break; }
                }
            }
            if (textPtr) mem_.writePString(textPtr, s);
            return true;
        }
        case 0xA827: // _HideDItem(theDialog, itemNo)
        case 0xA828: { // _ShowDItem(theDialog, itemNo)
            int16_t itemNo = static_cast<int16_t>(cpu_.pop16());
            uint32_t dlgPtr = cpu_.pop32();
            if (HLEDialog* dlg = findDialogByPtr(dlgPtr)) {
                if (itemNo >= 1 && itemNo <= static_cast<int16_t>(dlg->items.size())) {
                    dlg->items[static_cast<size_t>(itemNo - 1)].hidden = (op == 0xA827);
                }
            }
            return true;
        }
        // TextEdit Manager (authentic Mac OS 7.5.5 TERec offsets: selStart+32, selEnd+34, active+36,
        // just+58, teLength+60, hText+62, txFont+74, txFace+76, txMode+78, txSize+80, inPort+82, nLines+94)
        case 0xA9CC: return true; // _TEInit
        case 0xA83D: return handleTEDispatch(); // _TEDispatch
        case 0xA83E: // _TEStyleNew(destRect, viewRect) -> TEHandle
        case 0xA9D2: { // _TENew(destRect, viewRect) -> TEHandle
            uint32_t viewR = cpu_.pop32();
            uint32_t destR = cpu_.pop32();
            uint32_t hTE = mem_.newHandle(104, true);
            if (hTE) {
                uint32_t te = mem_.derefHandle(hTE);
                if (destR) mem_.writeRect(te + 0, mem_.readRect(destR));
                if (viewR) mem_.writeRect(te + 8, mem_.readRect(viewR));
                mem_.write16(te + 24, 14); // lineHeight
                mem_.write16(te + 26, 11); // fontAscent
                mem_.write16(te + 32, 0);  // selStart
                mem_.write16(te + 34, 0);  // selEnd
                mem_.write16(te + 36, 0);  // active
                mem_.write16(te + 58, 0);  // just (teFlushDefault / left)
                mem_.write16(te + 60, 0);  // teLength
                mem_.write32(te + 62, mem_.newHandle(0, true)); // hText (+62!)
                int16_t curFont = currentPort_ ? static_cast<int16_t>(mem_.read16(currentPort_ + 68))
                                               : static_cast<int16_t>(FONT_CHICAGO);
                mem_.write16(te + 74, static_cast<uint16_t>(curFont)); // txFont
                mem_.write16(te + 78, srcOr);                          // txMode
                mem_.write16(te + 80, 12);                             // txSize
                mem_.write32(te + 82, currentPort_);                   // inPort
                mem_.write16(te + 94, 1);                              // nLines
            }
            mem_.write32(cpu_.a[7], hTE);
            return true;
        }
        case 0xA9CD: { // _TEDispose(hTE)
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            if (teClickTrack_.active && teClickTrack_.hTE == h) teClickTrack_ = {};
            if (h) {
                uint32_t te = mem_.derefHandle(h);
                if (te) {
                    uint32_t txtH = mem_.read32(te + 62) & 0x00FFFFFFu;
                    if (txtH) mem_.disposeHandle(txtH);
                }
                mem_.disposeHandle(h);
            }
            return true;
        }
        case 0xA9CB: { // _TEGetText(hTE) -> CharsHandle
            uint32_t hTE = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t te = hTE ? mem_.derefHandle(hTE) : 0;
            uint32_t txtH = te ? mem_.read32(te + 62) : 0;
            mem_.write32(cpu_.a[7], txtH);
            return true;
        }
        case 0xA9CF: { // _TESetText(text, length, hTE)
            uint32_t hTE = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t len = cpu_.pop32();
            uint32_t ptr = cpu_.pop32() & 0x00FFFFFFu;
            if (hTE) {
                uint32_t safeLen = std::min<uint32_t>(len, 32767u);
                std::string s(safeLen, '\0');
                if (ptr && safeLen > 0 && ptr + safeLen <= RAM_SIZE) {
                    mem_.readBytes(ptr, s.data(), safeLen);
                }
                teWriteText(hTE, s);
                if (uint32_t te = mem_.derefHandle(hTE)) {
                    mem_.write16(te + 32, static_cast<uint16_t>(safeLen));
                    mem_.write16(te + 34, static_cast<uint16_t>(safeLen));
                }
            }
            return true;
        }
        case 0xA9D0: { // _TECalText(hTE)
            uint32_t hTE = cpu_.pop32() & 0x00FFFFFFu;
            if (uint32_t te = hTE ? mem_.derefHandle(hTE) : 0) {
                auto lines = teLayoutLines(hTE, teReadText(hTE));
                mem_.write16(te + 94, static_cast<uint16_t>(std::max<size_t>(1, lines.size())));
            }
            return true;
        }
        case 0xA9D1: { // _TESetSelect(selStart, selEnd, hTE)
            uint32_t hTE   = cpu_.pop32() & 0x00FFFFFFu;
            int32_t  sEnd  = static_cast<int32_t>(cpu_.pop32());
            int32_t  sBeg  = static_cast<int32_t>(cpu_.pop32());
            if (uint32_t te = hTE ? mem_.derefHandle(hTE) : 0) {
                int32_t len = static_cast<int32_t>(mem_.read16(te + 60));
                int32_t a = std::clamp<int32_t>(sBeg, 0, len);
                int32_t b = std::clamp<int32_t>(sEnd, 0, len);
                if (a > b) std::swap(a, b);
                mem_.write16(te + 32, static_cast<uint16_t>(a));
                mem_.write16(te + 34, static_cast<uint16_t>(b));
                teDraw(hTE, nullptr);
            }
            return true;
        }
        case 0xA9D3: { // _TEUpdate(rUpdate, hTE)
            uint32_t hTE = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t rP  = cpu_.pop32() & 0x00FFFFFFu;
            if (hTE) {
                MacRect r{};
                const MacRect* rp = nullptr;
                if (rP && rP + 8u <= RAM_SIZE) {
                    r = mem_.readRect(rP);
                    rp = &r;
                }
                teDraw(hTE, rp);
            }
            return true;
        }
        case 0xA9D4: { // _TEClick(pt, fExtend, hTE) — live multi-frame drag-selection & double-click word select!
            auto expandWordBounds = [](const std::string& s, int16_t off, int16_t& outStart, int16_t& outEnd) {
                int len = static_cast<int>(s.size());
                int pos = std::clamp<int>(off, 0, len);
                auto isWord = [](unsigned char c) { return std::isalnum(c) || c == '_'; };
                if (pos == len && pos > 0) --pos;
                if (pos < len && isWord(static_cast<unsigned char>(s[static_cast<size_t>(pos)]))) {
                    int a = pos, b = pos + 1;
                    while (a > 0 && isWord(static_cast<unsigned char>(s[static_cast<size_t>(a - 1)]))) --a;
                    while (b < len && isWord(static_cast<unsigned char>(s[static_cast<size_t>(b)]))) ++b;
                    outStart = static_cast<int16_t>(a);
                    outEnd   = static_cast<int16_t>(b);
                } else {
                    outStart = static_cast<int16_t>(std::clamp(pos, 0, len));
                    outEnd   = static_cast<int16_t>(std::min(len, pos + 1));
                }
            };

            if (!teClickTrack_.active) {
                uint32_t hTE    = mem_.read32(cpu_.a[7] + 0) & 0x00FFFFFFu;
                bool fExtend    = (mem_.read16(cpu_.a[7] + 4) & 0xFF00u) != 0;
                uint32_t ptVal  = mem_.read32(cpu_.a[7] + 6);
                uint32_t te     = hTE ? mem_.derefHandle(hTE) : 0;
                if (!te) {
                    cpu_.pop32(); cpu_.pop16(); cpu_.pop32();
                    return true;
                }
                MacPoint startPt = {static_cast<int16_t>((ptVal >> 16) & 0xFFFF),
                                    static_cast<int16_t>(ptVal & 0xFFFF)};
                std::string text = teReadText(hTE);
                int16_t hitOff = tePointToOffset(hTE, startPt);
                bool dblClick = !fExtend && (ticks_ - lastTEClickTick_ <= 30) &&
                                std::abs(static_cast<int>(startPt.h) - static_cast<int>(lastTEClickPt_.h)) <= 4 &&
                                std::abs(static_cast<int>(startPt.v) - static_cast<int>(lastTEClickPt_.v)) <= 4;
                lastTEClickTick_ = ticks_;
                lastTEClickPt_ = startPt;

                teClickTrack_ = {};
                teClickTrack_.active = true;
                teClickTrack_.hTE = hTE;
                teClickTrack_.wordMode = dblClick;

                int16_t selA = hitOff, selB = hitOff;
                if (dblClick) {
                    expandWordBounds(text, hitOff, selA, selB);
                    teClickTrack_.anchorStart = selA;
                    teClickTrack_.anchorEnd = selB;
                } else if (fExtend) {
                    int16_t oldA = static_cast<int16_t>(mem_.read16(te + 32));
                    int16_t oldB = static_cast<int16_t>(mem_.read16(te + 34));
                    int16_t anchor = (std::abs(hitOff - oldA) >= std::abs(hitOff - oldB)) ? oldA : oldB;
                    teClickTrack_.anchorStart = anchor;
                    teClickTrack_.anchorEnd = anchor;
                    selA = std::min(anchor, hitOff);
                    selB = std::max(anchor, hitOff);
                } else {
                    teClickTrack_.anchorStart = hitOff;
                    teClickTrack_.anchorEnd = hitOff;
                }

                mem_.write16(te + 32, static_cast<uint16_t>(selA));
                mem_.write16(te + 34, static_cast<uint16_t>(selB));
                mem_.writePoint(te + 28, startPt);
                mem_.write32(te + 46, ticks_);
                teDraw(hTE, nullptr);
            }

            bool done = !mouseBtnDown_;
            while (!events_.empty()) {
                MacEvent ev = events_.front();
                if (ev.what == MacEventWhat::mouseUp) {
                    events_.pop_front();
                    mousePos_ = ev.where;
                    mouseBtnDown_ = false;
                    done = true;
                    break;
                } else if (ev.what == MacEventWhat::nullEvent) {
                    events_.pop_front();
                } else {
                    break;
                }
            }

            if (uint32_t te = teClickTrack_.hTE ? mem_.derefHandle(teClickTrack_.hTE) : 0) {
                uint32_t port = mem_.read32(te + 82) & 0x00FFFFFFu;
                if (!port) port = currentPort_;
                MacPoint localPt = mousePos_;
                if (auto* w = findWindowByPtr(port)) {
                    MacRect pr = mem_.readRect(w->ptr + 16);
                    localPt = {static_cast<int16_t>(mousePos_.v - w->contentRect.top + pr.top),
                               static_cast<int16_t>(mousePos_.h - w->contentRect.left + pr.left)};
                }
                std::string text = teReadText(teClickTrack_.hTE);
                int16_t curOff = tePointToOffset(teClickTrack_.hTE, localPt);
                int16_t selA = 0, selB = 0;
                if (teClickTrack_.wordMode) {
                    int16_t wA = curOff, wB = curOff;
                    expandWordBounds(text, curOff, wA, wB);
                    selA = std::min(teClickTrack_.anchorStart, wA);
                    selB = std::max(teClickTrack_.anchorEnd, wB);
                } else {
                    selA = std::min(teClickTrack_.anchorStart, curOff);
                    selB = std::max(teClickTrack_.anchorEnd, curOff);
                }
                int16_t prevA = static_cast<int16_t>(mem_.read16(te + 32));
                int16_t prevB = static_cast<int16_t>(mem_.read16(te + 34));
                if (selA != prevA || selB != prevB) {
                    mem_.write16(te + 32, static_cast<uint16_t>(selA));
                    mem_.write16(te + 34, static_cast<uint16_t>(selB));
                    teDraw(teClickTrack_.hTE, nullptr);
                }
            }

            if (!done) {
                cpu_.pc = (cpu_.pc - 2) & 0x00FFFFFFu;
                idleYieldFrame_ = true;
                cpu_.requestYield();
                return true;
            }

            teClickTrack_.active = false;
            cpu_.pop32(); // hTE
            cpu_.pop16(); // fExtend
            cpu_.pop32(); // pt
            return true;
        }
        case 0xA9D5: { // _TECopy(hTE)
            uint32_t hTE = cpu_.pop32() & 0x00FFFFFFu;
            if (uint32_t te = hTE ? mem_.derefHandle(hTE) : 0) {
                std::string text = teReadText(hTE);
                size_t a = std::min<size_t>(mem_.read16(te + 32), text.size());
                size_t b = std::min<size_t>(mem_.read16(te + 34), text.size());
                if (b > a) {
                    teScrapText_ = text.substr(a, b - a);
                    setHostClipboardText(teScrapText_);
                }
            }
            return true;
        }
        case 0xA9D6: { // _TECut(hTE)
            uint32_t hTE = cpu_.pop32() & 0x00FFFFFFu;
            if (uint32_t te = hTE ? mem_.derefHandle(hTE) : 0) {
                std::string text = teReadText(hTE);
                size_t a = std::min<size_t>(mem_.read16(te + 32), text.size());
                size_t b = std::min<size_t>(mem_.read16(te + 34), text.size());
                if (b > a) {
                    teScrapText_ = text.substr(a, b - a);
                    setHostClipboardText(teScrapText_);
                    text.erase(a, b - a);
                    teWriteText(hTE, text);
                    if (uint32_t te2 = mem_.derefHandle(hTE)) {
                        mem_.write16(te2 + 32, static_cast<uint16_t>(a));
                        mem_.write16(te2 + 34, static_cast<uint16_t>(a));
                    }
                    teDraw(hTE, nullptr);
                }
            }
            return true;
        }
        case 0xA9D7: { // _TEDelete(hTE)
            uint32_t hTE = cpu_.pop32() & 0x00FFFFFFu;
            if (uint32_t te = hTE ? mem_.derefHandle(hTE) : 0) {
                std::string text = teReadText(hTE);
                size_t a = std::min<size_t>(mem_.read16(te + 32), text.size());
                size_t b = std::min<size_t>(mem_.read16(te + 34), text.size());
                if (b > a) {
                    text.erase(a, b - a);
                    teWriteText(hTE, text);
                    if (uint32_t te2 = mem_.derefHandle(hTE)) {
                        mem_.write16(te2 + 32, static_cast<uint16_t>(a));
                        mem_.write16(te2 + 34, static_cast<uint16_t>(a));
                    }
                    teDraw(hTE, nullptr);
                }
            }
            return true;
        }
        case 0xA9D8: // _TEActivate(hTE)
        case 0xA9D9: { // _TEDeactivate(hTE)
            uint32_t hTE = cpu_.pop32() & 0x00FFFFFFu;
            if (uint32_t te = hTE ? mem_.derefHandle(hTE) : 0) {
                mem_.write16(te + 36, (op == 0xA9D8) ? 1u : 0u);
                teDraw(hTE, nullptr);
            }
            return true;
        }
        case 0xA9DA: { cpu_.pop32(); return true; } // _TEIdle(hTE)
        case 0xA9DB: { // _TEPaste(hTE)
            uint32_t hTE = cpu_.pop32() & 0x00FFFFFFu;
            if (uint32_t te = hTE ? mem_.derefHandle(hTE) : 0) {
                std::string clip = getHostClipboardText();
                if (clip.empty()) clip = teScrapText_;
                std::string text = teReadText(hTE);
                size_t a = std::min<size_t>(mem_.read16(te + 32), text.size());
                size_t b = std::min<size_t>(mem_.read16(te + 34), text.size());
                if (b > a) text.erase(a, b - a);
                if (text.size() + clip.size() > 32767u) {
                    clip.resize(32767u - std::min<size_t>(text.size(), 32767u));
                }
                text.insert(a, clip);
                size_t newPos = a + clip.size();
                teWriteText(hTE, text);
                if (uint32_t te2 = mem_.derefHandle(hTE)) {
                    mem_.write16(te2 + 32, static_cast<uint16_t>(newPos));
                    mem_.write16(te2 + 34, static_cast<uint16_t>(newPos));
                }
                teDraw(hTE, nullptr);
            }
            return true;
        }
        case 0xA9DC: { // _TEKey(key, hTE)
            uint32_t hTE = cpu_.pop32() & 0x00FFFFFFu;
            uint8_t ch = static_cast<uint8_t>(cpu_.pop16() & 0xFFu);
            if (uint32_t te = hTE ? mem_.derefHandle(hTE) : 0) {
                std::string text = teReadText(hTE);
                size_t a = std::min<size_t>(mem_.read16(te + 32), text.size());
                size_t b = std::min<size_t>(mem_.read16(te + 34), text.size());
                if (ch == 0x1C) { // Left arrow
                    size_t np = (b > a) ? a : (a > 0 ? a - 1 : 0);
                    mem_.write16(te + 32, static_cast<uint16_t>(np));
                    mem_.write16(te + 34, static_cast<uint16_t>(np));
                    teDraw(hTE, nullptr);
                } else if (ch == 0x1D) { // Right arrow
                    size_t np = (b > a) ? b : std::min(text.size(), b + 1);
                    mem_.write16(te + 32, static_cast<uint16_t>(np));
                    mem_.write16(te + 34, static_cast<uint16_t>(np));
                    teDraw(hTE, nullptr);
                } else if (ch == 0x08 || ch == 0x7F) { // Backspace
                    if (b > a) {
                        text.erase(a, b - a);
                    } else if (a > 0) {
                        text.erase(a - 1, 1);
                        --a;
                    }
                    teWriteText(hTE, text);
                    if (uint32_t te2 = mem_.derefHandle(hTE)) {
                        mem_.write16(te2 + 32, static_cast<uint16_t>(a));
                        mem_.write16(te2 + 34, static_cast<uint16_t>(a));
                    }
                    teDraw(hTE, nullptr);
                } else if (ch == '\r' || ch == '\n' || (ch >= 0x20u && ch < 0x7Fu)) {
                    if (b > a) text.erase(a, b - a);
                    if (text.size() < 32767u) {
                        text.insert(a, 1, static_cast<char>(ch == '\n' ? '\r' : ch));
                        ++a;
                    }
                    teWriteText(hTE, text);
                    if (uint32_t te2 = mem_.derefHandle(hTE)) {
                        mem_.write16(te2 + 32, static_cast<uint16_t>(a));
                        mem_.write16(te2 + 34, static_cast<uint16_t>(a));
                    }
                    teDraw(hTE, nullptr);
                }
            }
            return true;
        }
        case 0xA9DD: { // _TEScroll(dh, dv, hTE)
            uint32_t hTE = cpu_.pop32() & 0x00FFFFFFu;
            int16_t dv = static_cast<int16_t>(cpu_.pop16());
            int16_t dh = static_cast<int16_t>(cpu_.pop16());
            if (uint32_t te = hTE ? mem_.derefHandle(hTE) : 0) {
                MacRect dr = mem_.readRect(te + 0);
                dr.left = static_cast<int16_t>(dr.left + dh);
                dr.right = static_cast<int16_t>(dr.right + dh);
                dr.top = static_cast<int16_t>(dr.top + dv);
                dr.bottom = static_cast<int16_t>(dr.bottom + dv);
                mem_.writeRect(te + 0, dr);
                teDraw(hTE, nullptr);
            }
            return true;
        }
        case 0xA9DE: { // _TEInsert(text, length, hTE)
            uint32_t hTE = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t len = cpu_.pop32();
            uint32_t ptr = cpu_.pop32() & 0x00FFFFFFu;
            if (uint32_t te = hTE ? mem_.derefHandle(hTE) : 0) {
                uint32_t safeLen = std::min<uint32_t>(len, 32767u);
                std::string ins(safeLen, '\0');
                if (ptr && safeLen > 0 && ptr + safeLen <= RAM_SIZE) {
                    mem_.readBytes(ptr, ins.data(), safeLen);
                }
                std::string text = teReadText(hTE);
                size_t a = std::min<size_t>(mem_.read16(te + 32), text.size());
                size_t b = std::min<size_t>(mem_.read16(te + 34), text.size());
                if (b > a) text.erase(a, b - a);
                if (text.size() + ins.size() > 32767u) {
                    ins.resize(32767u - std::min<size_t>(text.size(), 32767u));
                }
                text.insert(a, ins);
                size_t np = a + ins.size();
                teWriteText(hTE, text);
                if (uint32_t te2 = mem_.derefHandle(hTE)) {
                    mem_.write16(te2 + 32, static_cast<uint16_t>(np));
                    mem_.write16(te2 + 34, static_cast<uint16_t>(np));
                }
                teDraw(hTE, nullptr);
            }
            return true;
        }
        case 0xA813: { cpu_.pop32(); cpu_.pop16(); return true; } // _TEAutoView(fAuto, hTE)
        case 0xA9DF: { // _TESetJust(just, hTE)
            uint32_t hTE = cpu_.pop32() & 0x00FFFFFFu;
            int16_t just = static_cast<int16_t>(cpu_.pop16());
            if (uint32_t te = hTE ? mem_.derefHandle(hTE) : 0) {
                mem_.write16(te + 58, static_cast<uint16_t>(just));
            }
            return true;
        }
        case 0xA9CE: { // _TextBox(text, length, box, just)
            int16_t just = static_cast<int16_t>(cpu_.pop16());
            uint32_t boxP = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t len  = cpu_.pop32();
            uint32_t txtP = cpu_.pop32() & 0x00FFFFFFu;
            if (boxP && boxP + 8u <= RAM_SIZE) {
                MacRect box = mem_.readRect(boxP);
                uint32_t safeLen = std::min<uint32_t>(len, 4096u);
                std::string s(safeLen, '\0');
                if (txtP && safeLen > 0 && txtP + safeLen <= RAM_SIZE) {
                    mem_.readBytes(txtP, s.data(), safeLen);
                }
                syncQuickDrawFromPort(currentPort_);
                qd_.fillRect(box, QuickDraw::PAT_WHITE);
                int16_t font = qd_.state().txFont;
                int lh = std::max(12, BitmapFonts::lineHeight(font) + 2);
                int curY = box.top + lh - 3;
                size_t p = 0;
                int maxW = std::max(16, box.width() - 4);
                while (p < s.size() && curY <= box.bottom) {
                    size_t e = p;
                    size_t lastSp = std::string::npos;
                    while (e < s.size() && s[e] != '\r' && s[e] != '\n') {
                        if (s[e] == ' ') lastSp = e;
                        if (BitmapFonts::stringWidth(font, s.substr(p, e - p + 1)) > maxW && e > p) {
                            if (lastSp != std::string::npos && lastSp > p) e = lastSp;
                            break;
                        }
                        ++e;
                    }
                    std::string line = s.substr(p, e - p);
                    int lw = BitmapFonts::stringWidth(font, line);
                    int x = box.left + 2;
                    if (just == 1) x = box.left + std::max(0, (box.width() - lw) / 2);
                    else if (just == -1) x = box.right - lw - 2;
                    qd_.drawStringAt(static_cast<int16_t>(x), static_cast<int16_t>(curY), line);
                    p = e;
                    if (p < s.size() && (s[p] == '\r' || s[p] == '\n' || s[p] == ' ')) ++p;
                    curY += lh;
                }
            }
            return true;
        }
    }
    return false;
}

bool Toolbox::handleUtilityTrap(uint16_t op) {
    switch (op) {
        case 0xA9C8: { // _SysBeep(duration)
            cpu_.pop16();
            if (sysBeepEnabled_ && sysBeepVolume_ != 0) {
                beepPending_ = true;
            }
            return true;
        }
        case 0xA9E0: { // _Munger(h, offset, ptr1, len1, ptr2, len2) -> int32
            int32_t  len2   = static_cast<int32_t>(cpu_.pop32());
            uint32_t ptr2   = cpu_.pop32() & 0x00FFFFFFu;
            int32_t  len1   = static_cast<int32_t>(cpu_.pop32());
            uint32_t ptr1   = cpu_.pop32() & 0x00FFFFFFu;
            int32_t  offset = static_cast<int32_t>(cpu_.pop32());
            uint32_t h      = cpu_.pop32() & 0x00FFFFFFu;
            int32_t result = -1;
            if (h && offset >= 0) {
                uint32_t curSz = mem_.getHandleSize(h);
                uint32_t p = mem_.derefHandle(h);
                std::vector<uint8_t> buf(curSz);
                if (p && curSz > 0) mem_.readBytes(p, buf.data(), curSz);
                int32_t matchPos = -1;
                int32_t matchLen = 0;
                if (ptr1 == 0) {
                    matchPos = std::min<int32_t>(offset, static_cast<int32_t>(curSz));
                    matchLen = (len1 < 0) ? (static_cast<int32_t>(curSz) - matchPos)
                                          : std::min<int32_t>(len1, static_cast<int32_t>(curSz) - matchPos);
                } else if (len1 == 0) {
                    matchPos = std::min<int32_t>(offset, static_cast<int32_t>(curSz));
                    matchLen = 0;
                } else if (len1 > 0 && static_cast<uint32_t>(offset) < curSz) {
                    std::vector<uint8_t> needle(static_cast<size_t>(len1));
                    mem_.readBytes(ptr1, needle.data(), static_cast<size_t>(len1));
                    for (uint32_t i = static_cast<uint32_t>(offset); i + static_cast<uint32_t>(len1) <= curSz; ++i) {
                        if (std::memcmp(buf.data() + i, needle.data(), static_cast<size_t>(len1)) == 0) {
                            matchPos = static_cast<int32_t>(i);
                            matchLen = len1;
                            break;
                        }
                    }
                }
                if (matchPos >= 0) {
                    if (ptr2 == 0) {
                        result = matchPos; // Find-only mode
                    } else {
                        std::vector<uint8_t> repl(static_cast<size_t>(std::max<int32_t>(0, len2)));
                        if (!repl.empty()) mem_.readBytes(ptr2, repl.data(), repl.size());
                        buf.erase(buf.begin() + matchPos, buf.begin() + matchPos + matchLen);
                        buf.insert(buf.begin() + matchPos, repl.begin(), repl.end());
                        if (mem_.setHandleSize(h, static_cast<uint32_t>(buf.size()))) {
                            uint32_t np = mem_.derefHandle(h);
                            if (np && !buf.empty()) mem_.writeBytes(np, buf.data(), buf.size());
                        }
                        result = matchPos + static_cast<int32_t>(repl.size());
                    }
                }
            }
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(result));
            return true;
        }
        case 0xA9E6: // _InitAllPacks
            return true;
        case 0xA9E7: return handlePack0ListMgr(); // _Pack0 (List Manager!)
        case 0xA9EA: return handlePack3StdFile(); // _Pack3 (Standard File!)
        case 0xA9EB: return sane_.handleFP68K(cpu_, mem_);    // _Pack4 (Apple SANE FP68K!)
        case 0xA9EC: return sane_.handleElems68K(cpu_, mem_); // _Pack5 (Apple SANE Elems68K!)
        case 0xA9ED: return handlePack6Intl();    // _Pack6 (International Utilities!)
        case 0xA82D: return handleEditionMgr();   // _EditionMgr (Publish & Subscribe!)
        case 0xAA54: return handleTSMDispatch();  // _TSMDispatch (Text Services Manager!)
        case 0xAAAA: return handleMovieToolbox(); // _MovieToolbox (QuickTime!)
        case 0xABC9: return handleIconDispatch();    // _IconDispatch (Icon Utilities!)
        case 0xABEB: return handleDisplayDispatch(); // _DisplayDispatch (Display Manager!)
        case 0xABED: return handleDragDispatch();    // _DragDispatch (Drag Manager!)
        case 0xABF2: return handleThreadDispatch();  // _ThreadDispatch (Threads Manager!)
        case 0xA816: return handleAppleEvents();  // _Pack8 (Apple Events!)
        case 0xA82A: return handleComponentDispatch(); // _ComponentDispatch (Component Manager!)
        case 0xA82E: return handlePack12ColorPicker(); // _Pack12 (Color Picker!)
        case 0xAA80: return handleGetColorCommon(false); // _GetColor direct trap alias
        case 0xA830: return handlePack14Help();   // _Pack14 (Balloon Help Manager!)
        case 0xA831: return handlePictUtilDispatch(); // _PictUtilDispatch (Picture Utilities!)
        case 0xA895: return handleShutDown();         // _ShutDown (Shutdown Manager!)
        case 0xA823: { // _AliasDispatch / _FolderDispatch (FindFolder + Alias Manager!)
            return handleAliasDispatch();
        }
        case 0xAA52: { // _HighLevelFSDispatch (FSSpec File & Resource Manager routines!)
            uint16_t sel = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
            auto readSpec = [&](uint32_t sp, int16_t& vRef, int32_t& parID, std::string& name) {
                vRef = sp ? static_cast<int16_t>(mem_.read16(sp + 0)) : 0;
                parID = sp ? static_cast<int32_t>(mem_.read32(sp + 2)) : 0;
                name = sp ? mem_.readPString(sp + 6) : "";
            };
            switch (sel) {
                case 0x0001: { // FSMakeFSSpec(vRefNum:2, dirID:4, fileName:4, VAR spec:4) -> OSErr
                    uint32_t specPtr = cpu_.pop32();
                    uint32_t namePtr = cpu_.pop32();
                    int32_t  dirID   = static_cast<int32_t>(cpu_.pop32());
                    int16_t  vRef    = static_cast<int16_t>(cpu_.pop16());
                    std::string path = namePtr ? mem_.readPString(namePtr) : "";
                    int32_t parID = 0; std::string leaf;
                    int16_t err = vfs_.resolveParentAndName(vRef, dirID, path, parID, leaf);
                    if (err == MacVFS::noErr) {
                        if (specPtr) {
                            mem_.write16(specPtr + 0, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
                            mem_.write32(specPtr + 2, static_cast<uint32_t>(parID));
                            mem_.writePString(specPtr + 6, leaf, 63);
                        }
                        if (!vfs_.resolveNode(MacVFS::DEFAULT_VREFNUM, parID, leaf)) err = MacVFS::fnfErr;
                    }
                    mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
                    return true;
                }
                case 0x0002: // FSpOpenDF(spec:4, perm:2, VAR refNum:4) -> OSErr
                case 0x0003: { // FSpOpenRF(spec:4, perm:2, VAR refNum:4) -> OSErr
                    uint32_t refOut  = cpu_.pop32();
                    uint16_t permW   = cpu_.pop16();
                    uint32_t specPtr = cpu_.pop32();
                    uint8_t perm = static_cast<uint8_t>((permW >> 8) ? (permW >> 8) : (permW & 0xFF));
                    int16_t vRef = 0; int32_t parID = 0; std::string name;
                    readSpec(specPtr, vRef, parID, name);
                    int16_t outRef = 0;
                    int16_t err = vfs_.openFork(vRef, parID, name, sel == 0x0003, perm, outRef);
                    if (refOut) mem_.write16(refOut, static_cast<uint16_t>(outRef));
                    mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
                    return true;
                }
                case 0x0004: { // FSpCreate(spec:4, creator:4, fileType:4, scriptTag:2) -> OSErr
                    cpu_.pop16(); // scriptTag
                    uint32_t ftype   = cpu_.pop32();
                    uint32_t creator = cpu_.pop32();
                    uint32_t specPtr = cpu_.pop32();
                    int16_t vRef = 0; int32_t parID = 0; std::string name;
                    readSpec(specPtr, vRef, parID, name);
                    int16_t err = vfs_.createFile(vRef, parID, name, ftype, creator);
                    mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
                    return true;
                }
                case 0x0005: { // FSpDirCreate(spec:4, scriptTag:2, VAR createdDirID:4) -> OSErr
                    uint32_t idOut   = cpu_.pop32();
                    cpu_.pop16(); // scriptTag
                    uint32_t specPtr = cpu_.pop32();
                    int16_t vRef = 0; int32_t parID = 0; std::string name;
                    readSpec(specPtr, vRef, parID, name);
                    int32_t newID = 0;
                    int16_t err = vfs_.createDir(vRef, parID, name, newID);
                    if (idOut) mem_.write32(idOut, static_cast<uint32_t>(newID));
                    mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
                    return true;
                }
                case 0x0006: { // FSpDelete(spec:4) -> OSErr
                    uint32_t specPtr = cpu_.pop32();
                    int16_t vRef = 0; int32_t parID = 0; std::string name;
                    readSpec(specPtr, vRef, parID, name);
                    mem_.write16(cpu_.a[7], static_cast<uint16_t>(vfs_.deleteItem(vRef, parID, name)));
                    return true;
                }
                case 0x0007: { // FSpGetFInfo(spec:4, VAR fndrInfo:4) -> OSErr
                    uint32_t fiPtr   = cpu_.pop32();
                    uint32_t specPtr = cpu_.pop32();
                    int16_t vRef = 0; int32_t parID = 0; std::string name;
                    readSpec(specPtr, vRef, parID, name);
                    int16_t err = MacVFS::noErr;
                    const auto* n = vfs_.resolveNode(vRef, parID, name, &err);
                    if (n && !n->isDir) {
                        if (fiPtr) {
                            mem_.zeroBytes(fiPtr, 16);
                            mem_.write32(fiPtr + 0, n->fileType);
                            mem_.write32(fiPtr + 4, n->creator);
                            mem_.write16(fiPtr + 8, n->finderFlags);
                        }
                        err = MacVFS::noErr;
                    } else if (err == MacVFS::noErr) {
                        err = MacVFS::fnfErr;
                    }
                    mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
                    return true;
                }
                case 0x0008: { // FSpSetFInfo(spec:4, fndrInfo:4) -> OSErr
                    uint32_t fiPtr   = cpu_.pop32();
                    uint32_t specPtr = cpu_.pop32();
                    int16_t vRef = 0; int32_t parID = 0; std::string name;
                    readSpec(specPtr, vRef, parID, name);
                    int16_t err = MacVFS::noErr;
                    auto* n = vfs_.resolveNode(vRef, parID, name, &err);
                    if (n && !n->isDir && fiPtr) {
                        n->fileType    = mem_.read32(fiPtr + 0);
                        n->creator     = mem_.read32(fiPtr + 4);
                        n->finderFlags = mem_.read16(fiPtr + 8);
                        err = MacVFS::noErr;
                    } else if (err == MacVFS::noErr) {
                        err = MacVFS::fnfErr;
                    }
                    mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
                    return true;
                }
                case 0x0009: // FSpSetFLock(spec:4) -> OSErr
                case 0x000A: { // FSpRstFLock(spec:4) -> OSErr
                    uint32_t specPtr = cpu_.pop32();
                    int16_t vRef = 0; int32_t parID = 0; std::string name;
                    readSpec(specPtr, vRef, parID, name);
                    int16_t err = MacVFS::noErr;
                    auto* n = vfs_.resolveNode(vRef, parID, name, &err);
                    if (n) { n->locked = (sel == 0x0009); err = MacVFS::noErr; }
                    mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
                    return true;
                }
                case 0x000B: { // FSpRename(spec:4, newName:4) -> OSErr
                    uint32_t newPtr  = cpu_.pop32();
                    uint32_t specPtr = cpu_.pop32();
                    int16_t vRef = 0; int32_t parID = 0; std::string name;
                    readSpec(specPtr, vRef, parID, name);
                    std::string newName = newPtr ? mem_.readPString(newPtr) : "";
                    mem_.write16(cpu_.a[7], static_cast<uint16_t>(vfs_.renameItem(vRef, parID, name, newName)));
                    return true;
                }
                case 0x000C: // FSpCatMove(source:4, dest:4) -> OSErr
                case 0x000F: { // FSpExchangeFiles(source:4, dest:4) -> OSErr
                    cpu_.pop32(); cpu_.pop32();
                    mem_.write16(cpu_.a[7], 0);
                    return true;
                }
                case 0x000D: { // FSpOpenResFile(spec:4, permission:2) -> int16 refNum
                    uint16_t permW   = cpu_.pop16();
                    uint32_t specPtr = cpu_.pop32();
                    int8_t perm = static_cast<int8_t>((permW >> 8) ? (permW >> 8) : (permW & 0xFF));
                    int16_t vRef = 0; int32_t parID = 0; std::string name;
                    readSpec(specPtr, vRef, parID, name);
                    int16_t ref = vfs_.hOpenResFile(vRef, parID, name, perm, &mem_);
                    mem_.write16(cpu_.a[7], static_cast<uint16_t>(ref));
                    return true;
                }
                case 0x000E: { // FSpCreateResFile(spec:4, creator:4, fileType:4, scriptTag:2) -> void!
                    cpu_.pop16(); // scriptTag
                    uint32_t ftype   = cpu_.pop32();
                    uint32_t creator = cpu_.pop32();
                    uint32_t specPtr = cpu_.pop32();
                    int16_t vRef = 0; int32_t parID = 0; std::string name;
                    readSpec(specPtr, vRef, parID, name);
                    vfs_.hCreateResFile(vRef, parID, name, &mem_);
                    if (auto* n = vfs_.resolveNode(vRef, parID, name)) {
                        if (ftype) n->fileType = ftype;
                        if (creator) n->creator = creator;
                    }
                    return true;
                }
                default:
                    return false;
            }
        }
        case 0xA8B5: return handleScriptUtil();    // _ScriptUtil (StyledLineBreak / VisibleLength / DrawJust)
        case 0xA800: return handleSoundDispatch(); // _SoundDispatch (MIDI Mgr + Sound Mgr 3.0)
        case 0xA83F: { // _Long2Fix(x: long) -> Fixed
            int32_t x = static_cast<int32_t>(cpu_.pop32());
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(x << 16));
            return true;
        }
        case 0xA840: { // _Fix2Long(x: Fixed) -> long
            int32_t x = static_cast<int32_t>(cpu_.pop32());
            mem_.write32(cpu_.a[7], static_cast<uint32_t>((x + (x >= 0 ? 0x8000 : -0x8000)) >> 16));
            return true;
        }
        case 0xA96E: // _Dequeue(A0=qElem, A1=qHdr) -> D0 (register-based!)
        case 0xA96F: // _Enqueue(A0=qElem, A1=qHdr) (register-based!)
            cpu_.d[0] = 0;
            return true;
        case 0xA9B6: // _SystemEdit(editCmd) -> Boolean (authentic trap number!)
        case 0xA9C2: { cpu_.pop16(); mem_.write16(cpu_.a[7], 0); return true; } // _SysEdit(editCmd) -> Boolean
        case 0xA9C6: // _Secs2Date(D0=secs, A0=DateTimeRec*)
            if (cpu_.a[0]) mem_.zeroBytes(cpu_.a[0], 14);
            return true;
        case 0xA9C7: // _Date2Secs(A0=DateTimeRec*) -> D0=secs
            cpu_.d[0] = mem_.read32(lm::Time);
            return true;
        case 0xA9C9: { // _SysError(D0=errorID)
            char buf[80];
            std::snprintf(buf, sizeof(buf), "Application invoked _SysError(ID=%d)", static_cast<int16_t>(cpu_.d[0] & 0xFFFF));
            cpu_.lastError = buf;
            cpu_.halted = true;
            return true;
        }
        case 0xA9FF: // _DebugStr(aString)
        case 0xABFF: {
            uint32_t s = cpu_.pop32();
            std::string msg = s ? mem_.readPString(s) : std::string("DebugStr");
            cpu_.lastError = "DebugStr: " + msg;
            return true;
        }
        case 0xA9E2: { // _PtrToXHand(A0=srcPtr, A1=dstHandle, D0=size) -> A0=dstHandle, D0=err
            uint32_t src = cpu_.a[0], h = cpu_.a[1], sz = cpu_.d[0];
            bool ok = mem_.setHandleSize(h, sz);
            if (ok && src && sz > 0) mem_.blockMove(src, mem_.derefHandle(h), sz);
            cpu_.a[0] = h;
            cpu_.d[0] = ok ? 0u : static_cast<uint32_t>(-108);
            return true;
        }
        case 0xA9E4: { // _HandAndHand(A0=srcH, A1=dstH) -> D0=err
            uint32_t sH = cpu_.a[0], dH = cpu_.a[1];
            uint32_t sSz = mem_.getHandleSize(sH), dSz = mem_.getHandleSize(dH);
            bool ok = mem_.setHandleSize(dH, dSz + sSz);
            if (ok && sSz > 0) mem_.blockMove(mem_.derefHandle(sH), mem_.derefHandle(dH) + dSz, sSz);
            cpu_.d[0] = ok ? 0u : static_cast<uint32_t>(-108);
            return true;
        }
        case 0xA9EF: { // _PtrAndHand(A0=ptr, A1=dstH, D0=size) -> D0=err
            uint32_t ptr = cpu_.a[0], dH = cpu_.a[1], sSz = cpu_.d[0];
            uint32_t dSz = mem_.getHandleSize(dH);
            bool ok = mem_.setHandleSize(dH, dSz + sSz);
            if (ok && ptr && sSz > 0) mem_.blockMove(ptr, mem_.derefHandle(dH) + dSz, sSz);
            cpu_.d[0] = ok ? 0u : static_cast<uint32_t>(-108);
            return true;
        }
        case 0xA9E1: { // _HandToHand(A0=Handle) -> A0=copyHandle, D0=err
            uint32_t srcH = cpu_.a[0];
            uint32_t sz = mem_.getHandleSize(srcH);
            uint32_t dstH = mem_.newHandle(sz, false);
            if (dstH && srcH && sz > 0) mem_.blockMove(mem_.derefHandle(srcH), mem_.derefHandle(dstH), sz);
            cpu_.a[0] = dstH;
            cpu_.d[0] = dstH ? 0u : static_cast<uint32_t>(-108);
            return true;
        }
        case 0xA9E3: { // _PtrToHand(A0=srcPtr, D0=size) -> A0=Handle, D0=err
            uint32_t src = cpu_.a[0];
            uint32_t sz = cpu_.d[0];
            uint32_t h = mem_.newHandle(sz, false);
            if (h && src && sz > 0) mem_.blockMove(src, mem_.derefHandle(h), sz);
            cpu_.a[0] = h;
            cpu_.d[0] = h ? 0u : static_cast<uint32_t>(-108);
            return true;
        }
        case 0xA858: { // _BitAnd(v1, v2) -> long
            uint32_t v2 = cpu_.pop32(); uint32_t v1 = cpu_.pop32();
            mem_.write32(cpu_.a[7], v1 & v2); return true;
        }
        case 0xA859: { // _BitXor(v1, v2) -> long
            uint32_t v2 = cpu_.pop32(); uint32_t v1 = cpu_.pop32();
            mem_.write32(cpu_.a[7], v1 ^ v2); return true;
        }
        case 0xA85A: { // _BitNot(v) -> long
            uint32_t v = cpu_.pop32();
            mem_.write32(cpu_.a[7], ~v); return true;
        }
        case 0xA85B: { // _BitOr(v1, v2) -> long
            uint32_t v2 = cpu_.pop32(); uint32_t v1 = cpu_.pop32();
            mem_.write32(cpu_.a[7], v1 | v2); return true;
        }
        case 0xA85C: { // _BitShift(v, count: int16) -> long
            int16_t cnt = static_cast<int16_t>(cpu_.pop16());
            uint32_t v = cpu_.pop32();
            int s = cnt % 32;
            uint32_t r = (s >= 0) ? (v << s) : (v >> (-s));
            mem_.write32(cpu_.a[7], r); return true;
        }
        case 0xA85D: { // _BitTst(bytePtr, bitNum: long) -> Boolean
            uint32_t bit = cpu_.pop32();
            uint32_t ptr = cpu_.pop32();
            uint8_t b = mem_.read8(ptr + (bit >> 3));
            bool set = (b & (0x80u >> (bit & 7))) != 0;
            mem_.write16(cpu_.a[7], set ? 0x0100 : 0x0000);
            return true;
        }
        case 0xA85E: { // _BitSet(bytePtr, bitNum: long)
            uint32_t bit = cpu_.pop32(); uint32_t ptr = cpu_.pop32();
            uint32_t a = ptr + (bit >> 3);
            mem_.write8(a, static_cast<uint8_t>(mem_.read8(a) | (0x80u >> (bit & 7))));
            return true;
        }
        case 0xA85F: { // _BitClr(bytePtr, bitNum: long)
            uint32_t bit = cpu_.pop32(); uint32_t ptr = cpu_.pop32();
            uint32_t a = ptr + (bit >> 3);
            mem_.write8(a, static_cast<uint8_t>(mem_.read8(a) & ~(0x80u >> (bit & 7))));
            return true;
        }
        case 0xA86A: { // _HiWord(x: long) -> int16
            uint32_t x = cpu_.pop32();
            mem_.write16(cpu_.a[7], static_cast<uint16_t>((x >> 16) & 0xFFFF)); return true;
        }
        case 0xA86B: { // _LoWord(x: long) -> int16
            uint32_t x = cpu_.pop32();
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(x & 0xFFFF)); return true;
        }
        case 0xA868: { // _FixMul(a, b: Fixed) -> Fixed
            int64_t b = static_cast<int32_t>(cpu_.pop32());
            int64_t a = static_cast<int32_t>(cpu_.pop32());
            mem_.write32(cpu_.a[7], static_cast<uint32_t>((a * b) >> 16));
            return true;
        }
        case 0xA869: { // _FixRatio(numer, denom: int16) -> Fixed
            int32_t d = static_cast<int16_t>(cpu_.pop16());
            int32_t n = static_cast<int16_t>(cpu_.pop16());
            int32_t r = (d == 0) ? (n < 0 ? INT32_MIN : INT32_MAX) : ((n << 16) / d);
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(r));
            return true;
        }
        case 0xA86C: { // _FixRound(x: Fixed) -> int16
            int32_t x = static_cast<int32_t>(cpu_.pop32());
            mem_.write16(cpu_.a[7], static_cast<uint16_t>((x + 0x8000) >> 16));
            return true;
        }
        case 0xA84D: { // _FixDiv(a, b: Fixed) -> Fixed
            int64_t b = static_cast<int32_t>(cpu_.pop32());
            int64_t a = static_cast<int32_t>(cpu_.pop32());
            int32_t r = (b == 0) ? (a < 0 ? INT32_MIN : INT32_MAX) : static_cast<int32_t>((a << 16) / b);
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(r));
            return true;
        }
        case 0xA88F: { // _OSDispatch (MultiFinder Temporary Memory & Process Manager)
            int16_t sel = static_cast<int16_t>(cpu_.pop16());
            switch (sel) {
                case 21: { // TempMaxMem(VAR grow) -> Size
                    uint32_t growPtr = cpu_.pop32();
                    if (growPtr) mem_.write32(growPtr, 0);
                    mem_.write32(cpu_.a[7], mem_.maxBlock());
                    break;
                }
                case 22: { mem_.write32(cpu_.a[7], RAM_SIZE); break; } // TempTopMem -> Ptr
                case 24: { mem_.write32(cpu_.a[7], mem_.freeMem()); break; } // TempFreeMem -> Size
                case 29: { // TempNewHandle(logicalSize, VAR resultCode) -> Handle
                    uint32_t errPtr = cpu_.pop32();
                    uint32_t sz = cpu_.pop32();
                    uint32_t h = mem_.newHandle(sz, false);
                    if (errPtr) mem_.write16(errPtr, h ? 0 : static_cast<uint16_t>(-108));
                    mem_.write32(cpu_.a[7], h);
                    break;
                }
                case 30: { // TempHLock(h, VAR resultCode)
                    uint32_t errPtr = cpu_.pop32();
                    uint32_t h = cpu_.pop32();
                    mem_.hLock(h);
                    if (errPtr) mem_.write16(errPtr, 0);
                    break;
                }
                case 31: { // TempHUnlock(h, VAR resultCode)
                    uint32_t errPtr = cpu_.pop32();
                    uint32_t h = cpu_.pop32();
                    mem_.hUnlock(h);
                    if (errPtr) mem_.write16(errPtr, 0);
                    break;
                }
                case 32: { // TempDisposeHandle(h, VAR resultCode)
                    uint32_t errPtr = cpu_.pop32();
                    uint32_t h = cpu_.pop32();
                    if (h) mem_.disposeHandle(h);
                    if (errPtr) mem_.write16(errPtr, 0);
                    break;
                }
                case 0x0037: { // GetCurrentProcess(VAR PSN: ProcessSerialNumber*) -> OSErr
                    uint32_t psnPtr = cpu_.pop32() & 0x00FFFFFFu;
                    if (psnPtr) {
                        mem_.write32(psnPtr + 0, 0);
                        mem_.write32(psnPtr + 4, 2); // kCurrentProcess = {0, 2}
                    }
                    mem_.write16(cpu_.a[7], 0);
                    break;
                }
                case 0x0038: { // GetNextProcess(VAR PSN: ProcessSerialNumber*) -> OSErr
                    uint32_t psnPtr = cpu_.pop32() & 0x00FFFFFFu;
                    uint32_t hi = psnPtr ? mem_.read32(psnPtr + 0) : 0;
                    uint32_t lo = psnPtr ? mem_.read32(psnPtr + 4) : 0;
                    if (hi == 0 && lo == 0) {
                        if (psnPtr) { mem_.write32(psnPtr + 0, 0); mem_.write32(psnPtr + 4, 2); }
                        mem_.write16(cpu_.a[7], 0);
                    } else {
                        if (psnPtr) { mem_.write32(psnPtr + 0, 0); mem_.write32(psnPtr + 4, 0); }
                        mem_.write16(cpu_.a[7], static_cast<uint16_t>(-600)); // procNotFound
                    }
                    break;
                }
                case 0x0039: { // GetFrontProcess(VAR PSN: ProcessSerialNumber*) -> OSErr
                    uint32_t psnPtr = cpu_.pop32() & 0x00FFFFFFu;
                    if (psnPtr) {
                        mem_.write32(psnPtr + 0, 0);
                        mem_.write32(psnPtr + 4, 2);
                    }
                    mem_.write16(cpu_.a[7], 0);
                    break;
                }
                case 0x003A: { // GetProcessInformation(PSN*, VAR info*) -> OSErr
                    uint32_t infoPtr = cpu_.pop32() & 0x00FFFFFFu;
                    uint32_t psnPtr  = cpu_.pop32() & 0x00FFFFFFu;
                    bool validPsn = (psnPtr && mem_.read32(psnPtr + 0) == 0 && mem_.read32(psnPtr + 4) == 2);
                    if (!validPsn) {
                        mem_.write16(cpu_.a[7], static_cast<uint16_t>(-600)); // procNotFound
                        break;
                    }
                    if (infoPtr) {
                        uint32_t recLen = mem_.read32(infoPtr + 0);
                        if (recLen == 0) mem_.write32(infoPtr + 0, 60);
                        uint32_t namePtr = mem_.read32(infoPtr + 4) & 0x00FFFFFFu;
                        if (namePtr) mem_.writePString(namePtr, appName_, 31);
                        mem_.write32(infoPtr + 8, 0);
                        mem_.write32(infoPtr + 12, 2);
                        mem_.write32(infoPtr + 16, fourCC("APPL"));
                        uint32_t appCreator = fourCC("CMAC");
                        if (const auto* appNode = vfs_.findNodeById(vfs_.appNodeID())) {
                            if (appNode->creator) appCreator = appNode->creator;
                        }
                        mem_.write32(infoPtr + 20, appCreator);
                        mem_.write32(infoPtr + 24, 0x00001500u); // modeCanBackground | modeDoesActivateOnFGSwitch | modeAcceptRemoteEvents
                        mem_.write32(infoPtr + 28, HEAP_BASE);
                        mem_.write32(infoPtr + 32, RAM_SIZE);
                        mem_.write32(infoPtr + 36, mem_.freeMem());
                        if (recLen == 0 || recLen >= 48) {
                            mem_.write32(infoPtr + 40, 0);
                            mem_.write32(infoPtr + 44, 1); // processLauncher = System/Finder
                        }
                        if (recLen == 0 || recLen >= 56) {
                            mem_.write32(infoPtr + 48, 0);
                            mem_.write32(infoPtr + 52, ticks_); // processActiveTime
                        }
                        if (recLen == 0 || recLen >= 60) {
                            uint32_t specPtr = mem_.read32(infoPtr + 56) & 0x00FFFFFFu;
                            if (specPtr && specPtr + 70u <= RAM_SIZE) {
                                mem_.write16(specPtr + 0, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
                                mem_.write32(specPtr + 2, static_cast<uint32_t>(vfs_.appDirID()));
                                mem_.writePString(specPtr + 6, appName_, 63);
                            }
                        }
                    }
                    mem_.write16(cpu_.a[7], 0);
                    break;
                }
                case 0x003B: { // SetFrontProcess(PSN*) -> OSErr
                    uint32_t psnPtr = cpu_.pop32() & 0x00FFFFFFu;
                    bool validPsn = (psnPtr && mem_.read32(psnPtr + 0) == 0 && mem_.read32(psnPtr + 4) == 2);
                    if (validPsn) {
                        if (auto* fw = frontWindow()) {
                            fw->hilited = true;
                            fw->needsUpdate = true;
                        }
                        mem_.write16(cpu_.a[7], 0);
                    } else {
                        mem_.write16(cpu_.a[7], static_cast<uint16_t>(-600)); // procNotFound
                    }
                    break;
                }
                case 0x003C: { // WakeUpProcess(PSN*) -> OSErr
                    uint32_t psnPtr = cpu_.pop32() & 0x00FFFFFFu;
                    bool validPsn = (psnPtr && mem_.read32(psnPtr + 0) == 0 && mem_.read32(psnPtr + 4) == 2);
                    if (validPsn) {
                        idleYieldFrame_ = false;
                        consecutiveNullEvents_ = 0;
                        mem_.write16(cpu_.a[7], 0);
                    } else {
                        mem_.write16(cpu_.a[7], static_cast<uint16_t>(-600)); // procNotFound
                    }
                    break;
                }
                case 0x003D: { // SameProcess(PSN1*, PSN2*, VAR result*) -> OSErr
                    uint32_t resPtr = cpu_.pop32() & 0x00FFFFFFu;
                    uint32_t p2 = cpu_.pop32() & 0x00FFFFFFu;
                    uint32_t p1 = cpu_.pop32() & 0x00FFFFFFu;
                    bool same = (p1 && p2 &&
                                 mem_.read32(p1) == mem_.read32(p2) &&
                                 mem_.read32(p1 + 4) == mem_.read32(p2 + 4));
                    if (resPtr) mem_.write8(resPtr, same ? 1 : 0);
                    mem_.write16(cpu_.a[7], 0);
                    break;
                }
                default: return false;
            }
            return true;
        }
        case 0xA802: { // _SndAddModifier(chan, modifier, id, init) -> OSErr
            cpu_.pop32(); cpu_.pop16(); cpu_.pop32(); cpu_.pop32();
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0xA803: { // _SndDoImmediate(chan, cmd) -> OSErr
            uint32_t cmdPtr = cpu_.pop32();
            uint32_t chan   = cpu_.pop32();
            dispatchSoundCommand(chan, cmdPtr);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0xA806: { // _SndControl(id, cmd) -> OSErr
            cpu_.pop32(); cpu_.pop16();
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0xA807: { // _SndNewChannel(VAR chan, synth, init, userRoutine) -> OSErr
            cpu_.pop32(); cpu_.pop32(); cpu_.pop16();
            uint32_t chanPtr = cpu_.pop32();
            if (chanPtr && mem_.read32(chanPtr) == 0) {
                mem_.write32(chanPtr, mem_.newPtr(64, true));
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0xA801: { // _SndDisposeChannel(chan, quietNow) -> OSErr
            uint16_t quiet = cpu_.pop16();
            uint32_t chan  = cpu_.pop32() & 0x00FFFFFFu;
            if (dbStream_.active && dbStream_.chan == chan) {
                dbStream_.active = false;
            }
            if (audio_ && (quiet != 0 || chan == dbStream_.chan)) {
                audio_->stopChannel(static_cast<int>(chan));
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0xA804: { // _SndDoCommand(chan, cmd, noWait) -> OSErr
            cpu_.pop16(); // noWait
            uint32_t cmdPtr = cpu_.pop32();
            uint32_t chan   = cpu_.pop32();
            dispatchSoundCommand(chan, cmdPtr);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0xA805: { // _SndPlay(chan, sndHdl, async) -> OSErr
            cpu_.pop16(); // async
            uint32_t sndH = cpu_.pop32();
            uint32_t chan = cpu_.pop32();
            if (audio_ && sndH) {
                uint32_t p  = mem_.derefHandle(sndH);
                uint32_t sz = mem_.getHandleSize(sndH);
                if (p && sz > 0 && sz <= 4u * 1024u * 1024u) {
                    std::vector<uint8_t> buf(sz);
                    mem_.readBytes(p, buf.data(), sz);
                    audio_->playSndResource(buf.data(), buf.size(), static_cast<int>(chan & 0x00FFFFFFu));
                }
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0xA9EE: { // _Pack7 (NumToString / StringToNum)
            int16_t sel = static_cast<int16_t>(cpu_.pop16());
            if (sel == 0) { // NumToString: D0 = num, A0 = strPtr
                int32_t num = static_cast<int32_t>(cpu_.d[0]);
                mem_.writePString(cpu_.a[0] & 0x00FFFFFFu, std::to_string(num));
            } else if (sel == 1) { // StringToNum: A0 = strPtr -> D0 = num
                std::string s = mem_.readPString(cpu_.a[0] & 0x00FFFFFFu);
                size_t i = 0;
                while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
                bool neg = false;
                if (i < s.size() && (s[i] == '+' || s[i] == '-')) {
                    neg = (s[i] == '-');
                    ++i;
                }
                int64_t val = 0;
                while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
                    val = val * 10 + (s[i] - '0');
                    if (val > 0x80000000LL) val = 0x80000000LL;
                    ++i;
                }
                if (neg) val = -val;
                if (val < -2147483648LL) val = -2147483648LL;
                if (val > 2147483647LL) val = 2147483647LL;
                cpu_.d[0] = static_cast<uint32_t>(static_cast<int32_t>(val));
            }
            return true;
        }
        case 0xA9F9: { // _InfoScrap() -> PScrapStuff
            syncHostClipboardToScrap();
            if (scrapState_ > 0) rebuildScrapHandle();
            if (!scrapInfoPtr_) scrapInfoPtr_ = mem_.newPtr(16, true);
            if (!scrapNamePtr_) {
                scrapNamePtr_ = mem_.newPtr(32, true);
                if (scrapNamePtr_) mem_.writePString(scrapNamePtr_, "Clipboard File");
            }
            if (scrapInfoPtr_) {
                uint32_t totalSize = 0;
                const auto& srcList = (scrapState_ > 0) ? scrapEntries_ : unloadedScrapEntries_;
                for (const auto& e : srcList) {
                    totalSize += 8u + static_cast<uint32_t>(e.data.size()) + (e.data.size() & 1u);
                }
                mem_.write32(scrapInfoPtr_ + 0, totalSize);
                mem_.write32(scrapInfoPtr_ + 4, (scrapState_ > 0) ? scrapHandle_ : 0u);
                mem_.write16(scrapInfoPtr_ + 8, static_cast<uint16_t>(scrapCount_));
                mem_.write16(scrapInfoPtr_ + 10, static_cast<uint16_t>(scrapState_));
                mem_.write32(scrapInfoPtr_ + 12, scrapNamePtr_);
            }
            mem_.write32(cpu_.a[7], scrapInfoPtr_);
            return true;
        }
        case 0xA9FA: { // _UnloadScrap() -> long
            syncHostClipboardToScrap();
            if (scrapState_ > 0) {
                unloadedScrapEntries_ = scrapEntries_;
                if (scrapHandle_) {
                    mem_.disposeHandle(scrapHandle_);
                    scrapHandle_ = 0;
                }
                scrapState_ = 0;
            }
            mem_.write32(cpu_.a[7], 0);
            return true;
        }
        case 0xA9FB: { // _LoadScrap() -> long
            if (scrapState_ == 0) {
                scrapEntries_ = unloadedScrapEntries_;
                scrapState_ = 1;
                rebuildScrapHandle();
            }
            mem_.write32(cpu_.a[7], 0);
            return true;
        }
        case 0xA9FC: { // _ZeroScrap() -> int32 (noErr)
            scrapEntries_.clear();
            unloadedScrapEntries_.clear();
            scrapText_.clear();
            // Record current host clipboard baseline so external host changes still sync in later
            lastSyncedHostClip_ = getHostClipboardText();
            scrapCount_++;
            scrapState_ = 1;
            rebuildScrapHandle();
            mem_.write32(cpu_.a[7], 0);
            return true;
        }
        case 0xA9FE: { // _PutScrap(length: long, theType: ResType, source: Ptr) -> long
            uint32_t srcPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t theType = cpu_.pop32();
            int32_t  length  = static_cast<int32_t>(cpu_.pop32());
            if (length < 0 || static_cast<uint32_t>(length) > 4u * 1024u * 1024u) {
                mem_.write32(cpu_.a[7], static_cast<uint32_t>(-108)); // memFullErr
                return true;
            }
            if (scrapState_ == 0) {
                scrapEntries_ = unloadedScrapEntries_;
                scrapState_ = 1;
            }
            std::vector<uint8_t> bytes(static_cast<size_t>(length));
            if (length > 0 && srcPtr && srcPtr + static_cast<uint32_t>(length) <= RAM_SIZE) {
                mem_.readBytes(srcPtr, bytes.data(), bytes.size());
            }
            bool replaced = false;
            for (auto& e : scrapEntries_) {
                if (e.type == theType) {
                    e.data = bytes;
                    replaced = true;
                    break;
                }
            }
            if (!replaced) {
                scrapEntries_.push_back({theType, bytes});
            }
            if (theType == fourCC("TEXT")) {
                std::string hostText;
                hostText.reserve(bytes.size());
                for (uint8_t b : bytes) {
                    char ch = static_cast<char>(b);
                    hostText.push_back(ch == '\r' ? '\n' : ch); // Classic Mac CR -> host LF
                }
                setHostClipboardText(hostText);
                lastSyncedHostClip_ = hostText;
            }
            rebuildScrapHandle();
            mem_.write32(cpu_.a[7], 0); // noErr
            return true;
        }
        case 0xA9FD: { // _GetScrap(hDest: Handle, theType: ResType, offset: long*) -> long (byteCount or <0)
            uint32_t offPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t theType = cpu_.pop32();
            uint32_t hDest   = cpu_.pop32() & 0x00FFFFFFu;
            if (scrapState_ == 0) {
                scrapEntries_ = unloadedScrapEntries_;
                scrapState_ = 1;
                rebuildScrapHandle();
            }
            if (theType == fourCC("TEXT")) {
                syncHostClipboardToScrap();
            }
            uint32_t curOff = 0;
            for (const auto& e : scrapEntries_) {
                if (e.type == theType) {
                    if (offPtr) mem_.write32(offPtr, curOff + 8u);
                    if (hDest) {
                        if (mem_.setHandleSize(hDest, static_cast<uint32_t>(e.data.size()))) {
                            uint32_t dst = mem_.derefHandle(hDest);
                            if (dst && !e.data.empty()) {
                                mem_.writeBytes(dst, e.data.data(), e.data.size());
                            }
                        }
                    }
                    mem_.write32(cpu_.a[7], static_cast<uint32_t>(e.data.size()));
                    return true;
                }
                curOff += 8u + static_cast<uint32_t>(e.data.size()) + (e.data.size() & 1u);
            }
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(-102)); // noTypeErr
            return true;
        }
    }
    return false;
}

void Toolbox::syncControlRecordToRam(const HLEControl& c) {
    uint32_t p = mem_.derefHandle(c.handle);
    if (!p) return;
    // Authentic Inside Macintosh ControlRecord layout (preserve +0 nextControl, +24 contrlDefProc, +28 contrlData!)
    mem_.write32(p + 4, c.windowPtr);
    mem_.writeRect(p + 8, c.rect);
    mem_.write8(p + 16, c.visible ? 0xFFu : 0x00u);
    mem_.write8(p + 17, c.hilite);
    mem_.write16(p + 18, static_cast<uint16_t>(c.value));
    mem_.write16(p + 20, static_cast<uint16_t>(c.minVal));
    mem_.write16(p + 22, static_cast<uint16_t>(c.maxVal));
    mem_.write32(p + 32, c.actionProc);
    mem_.write32(p + 36, c.refCon);
    mem_.writePString(p + 40, c.title, 255);
}

void Toolbox::syncControlRecordFromRam(HLEControl& c) {
    uint32_t p = mem_.derefHandle(c.handle);
    if (!p) return;
    c.windowPtr  = mem_.read32(p + 4) & 0x00FFFFFFu;
    c.rect       = mem_.readRect(p + 8);
    c.visible    = (mem_.read8(p + 16) != 0);
    c.hilite     = mem_.read8(p + 17);
    c.value      = static_cast<int16_t>(mem_.read16(p + 18));
    c.minVal     = static_cast<int16_t>(mem_.read16(p + 20));
    c.maxVal     = static_cast<int16_t>(mem_.read16(p + 22));
    c.actionProc = mem_.read32(p + 32);
    c.refCon     = mem_.read32(p + 36);
    c.title      = mem_.readPString(p + 40);
}

int32_t Toolbox::callControlDefProc(HLEControl& c, int16_t message, uint32_t param, bool* okOut) {
    if (okOut) *okOut = false;
    if (!c.defProcHandle || !cdefFinishTramp_ || cdefDepth_ >= 4 || cpu_.halted) return 0;
    uint32_t codeAddr = mem_.derefHandle(c.defProcHandle) & 0x00FFFFFFu;
    if (codeAddr < 0x000400u || codeAddr + 2u > RAM_SIZE || mem_.read16(codeAddr) == 0) {
        c.defProcHandle = 0;
        return 0;
    }
    if (cpu_.a[7] < 0x000800u || cpu_.a[7] > RAM_SIZE - 64u) {
        c.defProcHandle = 0;
        return 0;
    }

    uint32_t savedD[8], savedA[8];
    for (int i = 0; i < 8; ++i) { savedD[i] = cpu_.d[i]; savedA[i] = cpu_.a[i]; }
    uint32_t savedPC = cpu_.pc;
    uint16_t savedSR = cpu_.sr;
    bool savedYield  = cpu_.yieldRequested;
    bool savedIdle   = idleYieldFrame_;
    bool savedHalted = cpu_.halted;
    std::string savedErr = cpu_.lastError;
    uint32_t savedTrampRet = trampolineReturnPC_;
    uint32_t savedPort = currentPort_;
    uint32_t savedCurrentA5 = mem_.read32(lm::CurrentA5);
    PortSurface savedSurf = qd_.targetSurface();
    GrafState savedQD = qd_.state();

    if (cpu_.a[5] == 0 && savedCurrentA5) cpu_.a[5] = savedCurrentA5;
    if (cpu_.a[5]) mem_.write32(lm::CurrentA5, cpu_.a[5]);

    if (c.windowPtr) {
        currentPort_ = c.windowPtr;
        if (qdGlobalsPtr_) mem_.write32(qdGlobalsPtr_, currentPort_);
        syncQuickDrawFromPort(currentPort_);
    }

    int16_t varCode = static_cast<int16_t>(c.procID & 0x000Fu);
    cpu_.push32(0);                                  // LongInt result slot
    uint32_t resultSP = cpu_.a[7];
    cpu_.push16(static_cast<uint16_t>(varCode));     // varCode
    cpu_.push32(c.handle);                           // theControl
    cpu_.push16(static_cast<uint16_t>(message));     // message
    cpu_.push32(param);                              // param
    cpu_.push32(cdefFinishTramp_);                   // return -> 0xAE7E

    cpu_.pc = codeAddr;
    cpu_.yieldRequested = false;
    cpu_.lastError.clear();
    cdefDepth_++;
    bool prevReturned = cdefReturned_;
    cdefReturned_ = false;

    int budget = 500000;
    while (!cdefReturned_ && !cpu_.halted && budget > 0) {
        int ran = cpu_.run(std::min(budget, 8192));
        budget -= ran;
        if (ran == 0) break;
    }

    bool ok = cdefReturned_ && !cpu_.halted && cpu_.lastError.empty() &&
              cpu_.a[7] >= 0x000400u && cpu_.a[7] + 4u <= RAM_SIZE;
    int32_t result = ok ? static_cast<int32_t>(mem_.read32(cpu_.a[7] == resultSP ? resultSP : cpu_.a[7])) : 0;
    if (!ok) {
        c.defProcHandle = 0; // permanently fall back to built-in standard CDEF
    }
    cdefReturned_ = prevReturned;
    cdefDepth_--;

    for (int i = 0; i < 8; ++i) { cpu_.d[i] = savedD[i]; cpu_.a[i] = savedA[i]; }
    cpu_.pc = savedPC;
    cpu_.sr = savedSR;
    cpu_.yieldRequested = savedYield;
    idleYieldFrame_ = savedIdle;
    cpu_.halted = savedHalted;
    cpu_.lastError = savedErr;
    trampolineReturnPC_ = savedTrampRet;
    mem_.write32(lm::CurrentA5, savedCurrentA5);
    currentPort_ = savedPort;
    if (qdGlobalsPtr_ && currentPort_) mem_.write32(qdGlobalsPtr_, currentPort_);
    qd_.setTargetSurface(savedSurf);
    qd_.state() = savedQD;
    if (currentPort_) syncQuickDrawFromPort(currentPort_);
    if (okOut) *okOut = ok;
    return result;
}

int16_t Toolbox::hitTestControlPart(const HLEControl& c, int16_t lh, int16_t lv) const {
    if (!c.rect.contains(lh, lv)) return 0;
    if (c.procID == 16) {
        int maxS = std::max(0, static_cast<int>(c.maxVal) - static_cast<int>(c.minVal));
        int pos  = std::clamp(static_cast<int>(c.value) - static_cast<int>(c.minVal), 0, maxS);
        int pageSz = std::max(1, maxS / 4);
        if (c.rect.width() > c.rect.height()) {
            int w = c.rect.width();
            int arrowW = std::min(16, std::max(8, w / 3));
            MacRect leftBtn  = {c.rect.top, c.rect.left, c.rect.bottom, static_cast<int16_t>(c.rect.left + arrowW)};
            MacRect rightBtn = {c.rect.top, static_cast<int16_t>(c.rect.right - arrowW), c.rect.bottom, c.rect.right};
            if (leftBtn.contains(lh, lv)) return 20;
            if (rightBtn.contains(lh, lv)) return 21;
            int trackL = leftBtn.right;
            int trackW = std::max(0, rightBtn.left - trackL);
            if (maxS > 0 && trackW >= 16) {
                int64_t totalW = std::max<int64_t>(1, static_cast<int64_t>(pageSz) + maxS);
                int maxThumbW = std::min(trackW, std::max(16, trackW - 2));
                int thumbW = static_cast<int>(std::clamp<int64_t>((static_cast<int64_t>(trackW) * std::max(16, pageSz)) / totalW,
                                                                  16, maxThumbW));
                int thumbRange = std::max(0, trackW - thumbW);
                int thumbL = trackL + (pos * thumbRange) / maxS;
                int thumbR = thumbL + thumbW;
                if (lh >= thumbL && lh < thumbR) return 129;
                return (lh < thumbL) ? 22 : 23;
            }
            return 22;
        }
        auto g = QuickDraw::computeVScrollBar(c.rect, pos, maxS, pageSz);
        if (g.upBtn.contains(lh, lv)) return 20;
        if (g.downBtn.contains(lh, lv)) return 21;
        if (!g.thumb.empty() && g.thumb.contains(lh, lv)) return 129;
        if (!g.thumb.empty() && lv < g.thumb.top) return 22;
        return 23;
    }
    int16_t baseProc = static_cast<int16_t>(c.procID & 0x000Fu);
    return (baseProc == 1 || baseProc == 2) ? 11 : 10;
}

void Toolbox::drawControl(HLEControl& c) {
    syncControlRecordFromRam(c);
    if (!c.visible) return;
    HLEWindow* w = findWindowByPtr(c.windowPtr);
    if (!w || !w->visible) return;
    if (c.defProcHandle) {
        bool okCdef = false;
        callControlDefProc(c, 0 /*drawCntl*/, 0, &okCdef);
        if (okCdef) return;
    }
    PortSurface savedSurf = qd_.targetSurface();
    qd_.clearTargetSurface();
    GrafState saved = qd_.state();
    qd_.resetClip();
    qd_.setOrigin(w->contentRect.left, w->contentRect.top);
    qd_.penNormal();
    qd_.setForeColor({0, 0, 0});
    qd_.setBackColor({255, 255, 255});
    int16_t baseProc = static_cast<int16_t>(c.procID & 0x000Fu);
    if (c.procID == 16) {
        int maxS = std::max(0, static_cast<int>(c.maxVal) - static_cast<int>(c.minVal));
        int pos  = std::clamp(static_cast<int>(c.value) - static_cast<int>(c.minVal), 0, maxS);
        if (c.rect.width() > c.rect.height()) {
            qd_.drawHScrollBar(c.rect, pos, maxS, std::max(1, maxS / 4), c.hilite < 254);
        } else {
            qd_.drawVScrollBar(c.rect, pos, maxS, std::max(1, maxS / 4), c.hilite < 254);
        }
    } else if (baseProc == 1 || baseProc == 2) {
        // CheckBox / RadioButton
        MacRect cb = {static_cast<int16_t>(c.rect.top + 2), c.rect.left,
                      static_cast<int16_t>(c.rect.top + 14), static_cast<int16_t>(c.rect.left + 12)};
        qd_.fillRect(cb, QuickDraw::PAT_WHITE);
        if (baseProc == 1) {
            qd_.frameRect(cb);
            if (c.hilite == 11) {
                qd_.frameRect({static_cast<int16_t>(cb.top + 1), static_cast<int16_t>(cb.left + 1),
                               static_cast<int16_t>(cb.bottom - 1), static_cast<int16_t>(cb.right - 1)});
            }
            if (c.value != 0) {
                qd_.moveTo(static_cast<int16_t>(cb.left + 1), static_cast<int16_t>(cb.top + 1));
                qd_.lineTo(static_cast<int16_t>(cb.right - 2), static_cast<int16_t>(cb.bottom - 2));
                qd_.moveTo(static_cast<int16_t>(cb.right - 2), static_cast<int16_t>(cb.top + 1));
                qd_.lineTo(static_cast<int16_t>(cb.left + 1), static_cast<int16_t>(cb.bottom - 2));
            }
        } else {
            qd_.frameOval(cb);
            if (c.hilite == 11) {
                qd_.frameOval({static_cast<int16_t>(cb.top + 1), static_cast<int16_t>(cb.left + 1),
                               static_cast<int16_t>(cb.bottom - 1), static_cast<int16_t>(cb.right - 1)});
            }
            if (c.value != 0) {
                qd_.fillOval({static_cast<int16_t>(cb.top + 3), static_cast<int16_t>(cb.left + 3),
                              static_cast<int16_t>(cb.bottom - 3), static_cast<int16_t>(cb.right - 3)},
                             QuickDraw::PAT_BLACK);
            }
        }
        qd_.state().txFont = FONT_CHICAGO;
        qd_.drawStringAt(static_cast<int16_t>(c.rect.left + 18), static_cast<int16_t>(c.rect.top + 12), c.title);
    } else {
        qd_.drawButton(c.rect, c.title, false, c.hilite != 0 && c.hilite < 254);
    }
    qd_.state() = saved;
    qd_.setTargetSurface(savedSurf);
    mem_.markDisplayDirty();
}

HLEList* Toolbox::findListByHandle(uint32_t h) {
    h &= 0x00FFFFFFu;
    for (auto& l : lists_) {
        if ((l.handle & 0x00FFFFFFu) == h) return &l;
    }
    return nullptr;
}

void Toolbox::syncListRecordToRam(const HLEList& lst) {
    uint32_t p = lst.handle ? (mem_.derefHandle(lst.handle) & 0x00FFFFFFu) : 0;
    if (!p || p + 88u > RAM_SIZE) return;
    int cellH = std::max<int>(1, lst.cellSize.v);
    int cellW = std::max<int>(1, lst.cellSize.h);
    int visRows = std::max(1, (lst.rView.height() + cellH - 1) / cellH);
    int visCols = std::max(1, (lst.rView.width() + cellW - 1) / cellW);
    MacRect vis = {
        static_cast<int16_t>(lst.dataBounds.top + lst.scrollRow),
        static_cast<int16_t>(lst.dataBounds.left + lst.scrollCol),
        static_cast<int16_t>(std::min<int>(lst.dataBounds.bottom, lst.dataBounds.top + lst.scrollRow + visRows)),
        static_cast<int16_t>(std::min<int>(lst.dataBounds.right, lst.dataBounds.left + lst.scrollCol + visCols))
    };
    // Authentic Inside Macintosh ListRec layout:
    // +0 rView(8), +8 port(4), +12 indent(4), +16 cellSize(4), +20 visible(8),
    // +36 selFlags(1), +37 lActive(1), +39 listFlags(1), +40 clikTime(4), +56 lastClick(4), +72 dataBounds(8)
    mem_.writeRect(p + 0, lst.rView);
    mem_.write32(p + 8, lst.windowPtr);
    mem_.writePoint(p + 16, lst.cellSize);
    mem_.writeRect(p + 20, vis);
    mem_.write8(p + 36, lst.selFlags);
    mem_.write8(p + 37, lst.active ? 0xFFu : 0x00u);
    mem_.write8(p + 39, lst.doDraw ? 0x08u : 0x00u);
    mem_.write32(p + 40, lst.lastClickTick);
    mem_.writePoint(p + 56, {lst.lastClickRow, lst.lastClickCol});
    mem_.write32(p + 64, lst.ldefHandle);
    mem_.writeRect(p + 72, lst.dataBounds);
}

bool Toolbox::callListDefProc(HLEList& lst, int16_t message, bool selected,
                              const MacRect* cellRect, uint32_t cellVal,
                              int16_t dataOffset, int16_t dataLen) {
    if (!lst.ldefHandle || lst.ldefFailed || !ldefFinishTramp_ || ldefDepth_ >= 4 || cpu_.halted) return false;
    uint32_t codeAddr = mem_.derefHandle(lst.ldefHandle) & 0x00FFFFFFu;
    if (codeAddr < 0x000400u || codeAddr + 2u > RAM_SIZE || mem_.read16(codeAddr) == 0) {
        lst.ldefFailed = true;
        return false;
    }
    if (cpu_.a[7] < 0x000800u || cpu_.a[7] > RAM_SIZE - 64u) {
        lst.ldefFailed = true;
        return false;
    }

    syncListRecordToRam(lst);

    uint32_t savedD[8], savedA[8];
    for (int i = 0; i < 8; ++i) { savedD[i] = cpu_.d[i]; savedA[i] = cpu_.a[i]; }
    uint32_t savedPC = cpu_.pc;
    uint16_t savedSR = cpu_.sr;
    bool savedYield  = cpu_.yieldRequested;
    bool savedIdle   = idleYieldFrame_;
    bool savedHalted = cpu_.halted;
    std::string savedErr = cpu_.lastError;
    uint32_t savedTrampRet = trampolineReturnPC_;
    uint32_t savedPort = currentPort_;
    uint32_t savedCurrentA5 = mem_.read32(lm::CurrentA5);
    PortSurface savedSurf = qd_.targetSurface();
    GrafState savedQD = qd_.state();

    if (cpu_.a[5] == 0 && savedCurrentA5) cpu_.a[5] = savedCurrentA5;
    if (cpu_.a[5]) mem_.write32(lm::CurrentA5, cpu_.a[5]);

    if (lst.windowPtr) {
        currentPort_ = lst.windowPtr;
        if (qdGlobalsPtr_) mem_.write32(qdGlobalsPtr_, currentPort_);
        syncQuickDrawFromPort(currentPort_);
    }

    uint32_t rectPtr = 0;
    if (cellRect) {
        rectPtr = mem_.newPtr(8, true);
        if (rectPtr) mem_.writeRect(rectPtr, *cellRect);
    }

    // Pascal LDEF signature:
    // procedure MyLDEF(lMessage: Integer; lSelect: Boolean; lRect: RectPtr; lCell: Cell;
    //                  lDataOffset: Integer; lDataLen: Integer; lHandle: ListHandle)
    cpu_.push16(static_cast<uint16_t>(message));
    cpu_.push16(selected ? 0x0100u : 0x0000u);
    cpu_.push32(rectPtr);
    cpu_.push32(cellVal);
    cpu_.push16(static_cast<uint16_t>(dataOffset));
    cpu_.push16(static_cast<uint16_t>(dataLen));
    cpu_.push32(lst.handle);
    cpu_.push32(ldefFinishTramp_);

    cpu_.pc = codeAddr;
    cpu_.yieldRequested = false;
    cpu_.lastError.clear();
    ldefDepth_++;
    bool prevReturned = ldefReturned_;
    ldefReturned_ = false;

    int budget = 250000;
    while (!ldefReturned_ && !cpu_.halted && budget > 0) {
        int ran = cpu_.run(std::min(budget, 8192));
        budget -= ran;
        if (ran == 0) break;
    }

    bool ok = ldefReturned_ && !cpu_.halted && cpu_.lastError.empty();
    if (!ok) {
        lst.ldefFailed = true;
    }

    ldefReturned_ = prevReturned;
    ldefDepth_--;
    if (rectPtr) mem_.disposePtr(rectPtr);

    for (int i = 0; i < 8; ++i) { cpu_.d[i] = savedD[i]; cpu_.a[i] = savedA[i]; }
    cpu_.pc = savedPC;
    cpu_.sr = savedSR;
    cpu_.yieldRequested = savedYield;
    idleYieldFrame_ = savedIdle;
    cpu_.halted = savedHalted;
    cpu_.lastError = savedErr;
    trampolineReturnPC_ = savedTrampRet;
    mem_.write32(lm::CurrentA5, savedCurrentA5);
    currentPort_ = savedPort;
    if (qdGlobalsPtr_ && currentPort_) mem_.write32(qdGlobalsPtr_, currentPort_);
    qd_.setTargetSurface(savedSurf);
    qd_.state() = savedQD;
    if (currentPort_) syncQuickDrawFromPort(currentPort_);
    return ok;
}

void Toolbox::clampListScroll(HLEList& lst) {
    int cellH = std::max<int>(1, lst.cellSize.v);
    int cellW = std::max<int>(1, lst.cellSize.h);
    int totalRows = std::max(0, static_cast<int>(lst.dataBounds.bottom) - static_cast<int>(lst.dataBounds.top));
    int totalCols = std::max(0, static_cast<int>(lst.dataBounds.right) - static_cast<int>(lst.dataBounds.left));
    int fullRows  = std::max(1, lst.rView.height() / cellH);
    int fullCols  = std::max(1, lst.rView.width() / cellW);
    int maxRowScroll = std::max(0, totalRows - fullRows);
    int maxColScroll = std::max(0, totalCols - fullCols);
    lst.scrollRow = static_cast<int16_t>(std::clamp<int>(lst.scrollRow, 0, maxRowScroll));
    lst.scrollCol = static_cast<int16_t>(std::clamp<int>(lst.scrollCol, 0, maxColScroll));
}

void Toolbox::drawList(HLEList& lst) {
    if (!lst.doDraw) return;
    HLEWindow* w = findWindowByPtr(lst.windowPtr);
    if (!w || !w->visible) return;
    PortSurface savedSurf = qd_.targetSurface();
    qd_.clearTargetSurface();
    GrafState saved = qd_.state();
    qd_.setOrigin(w->contentRect.left, w->contentRect.top);
    qd_.penNormal();
    qd_.setForeColor({0, 0, 0});
    qd_.setBackColor({255, 255, 255});

    MacRect gClip = {
        static_cast<int16_t>(lst.rView.top + w->contentRect.top),
        static_cast<int16_t>(lst.rView.left + w->contentRect.left),
        static_cast<int16_t>(lst.rView.bottom + w->contentRect.top),
        static_cast<int16_t>(lst.rView.right + w->contentRect.left)
    };
    qd_.setClipRect(gClip);
    qd_.fillRect(lst.rView, QuickDraw::PAT_WHITE);
    qd_.state().txFont = FONT_GENEVA;
    qd_.state().txFace = STYLE_PLAIN;

    int cellH = std::max<int>(10, lst.cellSize.v);
    int cellW = std::max<int>(12, lst.cellSize.h);
    int startRow = lst.dataBounds.top + lst.scrollRow;
    int startCol = lst.dataBounds.left + lst.scrollCol;
    for (int r = startRow; r < lst.dataBounds.bottom; ++r) {
        int y = lst.rView.top + (r - startRow) * cellH;
        if (y >= lst.rView.bottom) break;
        for (int c = startCol; c < lst.dataBounds.right; ++c) {
            int x = lst.rView.left + (c - startCol) * cellW;
            if (x >= lst.rView.right) break;
            uint32_t key = (static_cast<uint32_t>(static_cast<uint16_t>(r)) << 16) |
                            static_cast<uint16_t>(c);
            auto it = lst.cells.find(key);
            auto sit = lst.selected.find(key);
            bool sel = (sit != lst.selected.end() && sit->second);
            MacRect cr = {
                static_cast<int16_t>(y),
                static_cast<int16_t>(x),
                static_cast<int16_t>(std::min<int>(lst.rView.bottom, y + cellH)),
                static_cast<int16_t>(std::min<int>(lst.rView.right, x + cellW))
            };
            if (lst.ldefHandle && !lst.ldefFailed) {
                int16_t dLen = (it != lst.cells.end())
                    ? static_cast<int16_t>(std::min<size_t>(it->second.size(), 32767u)) : 0;
                if (callListDefProc(lst, 1 /*lDrawMsg*/, sel, &cr, key, 0, dLen)) {
                    continue;
                }
            }
            if (sel) {
                if (lst.active) {
                    if (qd_.colorMode()) qd_.fillRectRGB(cr, {176, 210, 255});
                    else qd_.fillRect(cr, QuickDraw::PAT_BLACK);
                } else {
                    qd_.frameRect(cr);
                }
            }
            if (it != lst.cells.end() && !it->second.empty()) {
                std::string s(reinterpret_cast<const char*>(it->second.data()), it->second.size());
                qd_.state().txMode = (sel && lst.active && !qd_.colorMode()) ? srcBic : srcOr;
                qd_.drawStringAt(static_cast<int16_t>(cr.left + 4),
                                 static_cast<int16_t>(y + std::max(9, cellH - 3)), s);
            }
        }
    }

    // Frame outer border + optional classic vertical & horizontal scrollbars
    qd_.resetClip();
    qd_.frameRect({static_cast<int16_t>(lst.rView.top - 1), static_cast<int16_t>(lst.rView.left - 1),
                   static_cast<int16_t>(lst.rView.bottom + 1), static_cast<int16_t>(lst.rView.right + 1)});
    if (lst.hasVScroll) {
        MacRect vsb = {static_cast<int16_t>(lst.rView.top - 1), lst.rView.right,
                       static_cast<int16_t>(lst.rView.bottom + 1), static_cast<int16_t>(lst.rView.right + 16)};
        int totalRows = std::max(0, static_cast<int>(lst.dataBounds.bottom) - static_cast<int>(lst.dataBounds.top));
        int pageRows  = std::max(1, lst.rView.height() / cellH);
        int maxS = std::max(0, totalRows - pageRows);
        qd_.drawVScrollBar(vsb, lst.scrollRow, maxS, pageRows, lst.active);
    }
    if (lst.hasHScroll) {
        MacRect hsb = {lst.rView.bottom, static_cast<int16_t>(lst.rView.left - 1),
                       static_cast<int16_t>(lst.rView.bottom + 16), static_cast<int16_t>(lst.rView.right + 1)};
        qd_.fillRect(hsb, QuickDraw::PAT_WHITE);
        qd_.frameRect(hsb);
    }

    qd_.state() = saved;
    qd_.setTargetSurface(savedSurf);
    mem_.markDisplayDirty();
}

bool Toolbox::handlePack0ListMgr() {
    int16_t sel = static_cast<int16_t>(cpu_.pop16());
    auto makeKey = [](int16_t r, int16_t c) -> uint32_t {
        return (static_cast<uint32_t>(static_cast<uint16_t>(r)) << 16) | static_cast<uint16_t>(c);
    };
    auto keyRow = [](uint32_t k) -> int16_t { return static_cast<int16_t>((k >> 16) & 0xFFFFu); };
    auto keyCol = [](uint32_t k) -> int16_t { return static_cast<int16_t>(k & 0xFFFFu); };

    switch (sel) {
        case 0x0000: { // LActivate(act:2, lHandle:4)
            uint32_t lh = cpu_.pop32();
            bool act = (cpu_.pop16() & 0xFF00u) != 0;
            if (auto* l = findListByHandle(lh)) {
                l->active = act;
                syncListRecordToRam(*l);
                drawList(*l);
            }
            return true;
        }
        case 0x0004: { // LAddColumn(count:2, colNum:2, lHandle:4) -> int16
            uint32_t lh = cpu_.pop32();
            int16_t colNum = static_cast<int16_t>(cpu_.pop16());
            int16_t count  = static_cast<int16_t>(cpu_.pop16());
            int16_t added = colNum;
            if (auto* l = findListByHandle(lh); l && count > 0) {
                added = std::clamp<int16_t>(colNum, l->dataBounds.left, l->dataBounds.right);
                if (added < l->dataBounds.right) {
                    std::unordered_map<uint32_t, std::vector<uint8_t>> shiftedCells;
                    for (auto& kv : l->cells) {
                        int16_t r = keyRow(kv.first), c = keyCol(kv.first);
                        if (c >= added) c = static_cast<int16_t>(c + count);
                        shiftedCells[makeKey(r, c)] = std::move(kv.second);
                    }
                    l->cells = std::move(shiftedCells);
                    std::unordered_map<uint32_t, bool> shiftedSel;
                    for (const auto& kv : l->selected) {
                        int16_t r = keyRow(kv.first), c = keyCol(kv.first);
                        if (c >= added) c = static_cast<int16_t>(c + count);
                        shiftedSel[makeKey(r, c)] = kv.second;
                    }
                    l->selected = std::move(shiftedSel);
                }
                l->dataBounds.right = static_cast<int16_t>(l->dataBounds.right + count);
                clampListScroll(*l);
                syncListRecordToRam(*l);
                if (l->doDraw) drawList(*l);
            }
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(added));
            return true;
        }
        case 0x0008: { // LAddRow(count:2, rowNum:2, lHandle:4) -> int16
            uint32_t lh = cpu_.pop32();
            int16_t rowNum = static_cast<int16_t>(cpu_.pop16());
            int16_t count  = static_cast<int16_t>(cpu_.pop16());
            int16_t added = rowNum;
            if (auto* l = findListByHandle(lh); l && count > 0) {
                added = std::clamp<int16_t>(rowNum, l->dataBounds.top, l->dataBounds.bottom);
                if (added < l->dataBounds.bottom) {
                    std::unordered_map<uint32_t, std::vector<uint8_t>> shiftedCells;
                    for (auto& kv : l->cells) {
                        int16_t r = keyRow(kv.first), c = keyCol(kv.first);
                        if (r >= added) r = static_cast<int16_t>(r + count);
                        shiftedCells[makeKey(r, c)] = std::move(kv.second);
                    }
                    l->cells = std::move(shiftedCells);
                    std::unordered_map<uint32_t, bool> shiftedSel;
                    for (const auto& kv : l->selected) {
                        int16_t r = keyRow(kv.first), c = keyCol(kv.first);
                        if (r >= added) r = static_cast<int16_t>(r + count);
                        shiftedSel[makeKey(r, c)] = kv.second;
                    }
                    l->selected = std::move(shiftedSel);
                }
                l->dataBounds.bottom = static_cast<int16_t>(l->dataBounds.bottom + count);
                clampListScroll(*l);
                syncListRecordToRam(*l);
                if (l->doDraw) drawList(*l);
            }
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(added));
            return true;
        }
        case 0x000C: { // LAddToCell(dataPtr:4, dataLen:2, theCell:4, lHandle:4)
            uint32_t lh = cpu_.pop32();
            uint32_t cell = cpu_.pop32();
            int16_t dlen = static_cast<int16_t>(cpu_.pop16());
            uint32_t dptr = cpu_.pop32() & 0x00FFFFFFu;
            if (auto* l = findListByHandle(lh); l && dptr && dlen > 0) {
                auto& vec = l->cells[cell];
                size_t oldSz = vec.size();
                vec.resize(oldSz + static_cast<size_t>(dlen));
                mem_.readBytes(dptr, vec.data() + oldSz, static_cast<uint32_t>(dlen));
                if (l->doDraw) drawList(*l);
            }
            return true;
        }
        case 0x0010: { // LAutoScroll(lHandle:4) — scroll first selected cell into view!
            uint32_t lh = cpu_.pop32();
            if (auto* l = findListByHandle(lh)) {
                bool found = false;
                int16_t selR = l->dataBounds.top, selC = l->dataBounds.left;
                for (int r = l->dataBounds.top; r < l->dataBounds.bottom && !found; ++r) {
                    for (int c = l->dataBounds.left; c < l->dataBounds.right; ++c) {
                        auto sit = l->selected.find(makeKey(static_cast<int16_t>(r), static_cast<int16_t>(c)));
                        if (sit != l->selected.end() && sit->second) {
                            selR = static_cast<int16_t>(r);
                            selC = static_cast<int16_t>(c);
                            found = true;
                            break;
                        }
                    }
                }
                if (found) {
                    int cellH = std::max<int>(1, l->cellSize.v);
                    int cellW = std::max<int>(1, l->cellSize.h);
                    int visRows = std::max(1, l->rView.height() / cellH);
                    int visCols = std::max(1, l->rView.width() / cellW);
                    int relR = selR - l->dataBounds.top;
                    int relC = selC - l->dataBounds.left;
                    if (relR < l->scrollRow) l->scrollRow = static_cast<int16_t>(relR);
                    else if (relR >= l->scrollRow + visRows) l->scrollRow = static_cast<int16_t>(relR - visRows + 1);
                    if (relC < l->scrollCol) l->scrollCol = static_cast<int16_t>(relC);
                    else if (relC >= l->scrollCol + visCols) l->scrollCol = static_cast<int16_t>(relC - visCols + 1);
                    clampListScroll(*l);
                    syncListRecordToRam(*l);
                    if (l->doDraw) drawList(*l);
                }
            }
            return true;
        }
        case 0x0014: { // LCellSize(cSize:4, lHandle:4)
            uint32_t lh = cpu_.pop32();
            uint32_t sz = cpu_.pop32();
            if (auto* l = findListByHandle(lh)) {
                int16_t ch = static_cast<int16_t>((sz >> 16) & 0xFFFF);
                int16_t cw = static_cast<int16_t>(sz & 0xFFFF);
                if (ch > 0) l->cellSize.v = ch;
                if (cw > 0) l->cellSize.h = cw;
                clampListScroll(*l);
                syncListRecordToRam(*l);
                if (l->doDraw) drawList(*l);
            }
            return true;
        }
        case 0x0018: { // LClick(pt:4, modifiers:2, lHandle:4) -> Boolean (true = double-click!)
            uint32_t lh = cpu_.pop32();
            uint16_t mods = cpu_.pop16();
            uint32_t ptVal = cpu_.pop32();
            int16_t v = static_cast<int16_t>((ptVal >> 16) & 0xFFFF);
            int16_t h = static_cast<int16_t>(ptVal & 0xFFFF);
            bool isDblClick = false;
            if (auto* l = findListByHandle(lh)) {
                // Sync selFlags from RAM in case app modified (**lHandle).selFlags
                if (uint32_t lp = mem_.derefHandle(l->handle)) l->selFlags = mem_.read8(lp + 36);
                int cellH = std::max<int>(10, l->cellSize.v);
                int cellW = std::max<int>(12, l->cellSize.h);
                if (l->hasVScroll && h >= l->rView.right && h < l->rView.right + 16 &&
                    v >= l->rView.top - 1 && v <= l->rView.bottom + 1) {
                    int pageRows = std::max(1, l->rView.height() / cellH);
                    if (v < l->rView.top + 16) l->scrollRow--;
                    else if (v >= l->rView.bottom - 16) l->scrollRow++;
                    else if (v < (l->rView.top + l->rView.bottom) / 2) l->scrollRow = static_cast<int16_t>(l->scrollRow - pageRows);
                    else l->scrollRow = static_cast<int16_t>(l->scrollRow + pageRows);
                    clampListScroll(*l);
                    syncListRecordToRam(*l);
                    if (l->doDraw) drawList(*l);
                } else if (l->hasHScroll && v >= l->rView.bottom && v < l->rView.bottom + 16 &&
                           h >= l->rView.left - 1 && h <= l->rView.right + 1) {
                    if (h < (l->rView.left + l->rView.right) / 2) l->scrollCol--;
                    else l->scrollCol++;
                    clampListScroll(*l);
                    syncListRecordToRam(*l);
                    if (l->doDraw) drawList(*l);
                } else if (l->rView.contains(h, v)) {
                    int row = l->dataBounds.top + l->scrollRow + (v - l->rView.top) / cellH;
                    int col = l->dataBounds.left + l->scrollCol + (h - l->rView.left) / cellW;
                    if (row >= l->dataBounds.top && row < l->dataBounds.bottom &&
                        col >= l->dataBounds.left && col < l->dataBounds.right) {
                        bool onlyOne = (l->selFlags & 0x80u) != 0;
                        bool shift = (mods & 0x0200u) != 0 && !onlyOne;
                        bool cmd   = (mods & 0x0100u) != 0 && !onlyOne;
                        uint32_t k = makeKey(static_cast<int16_t>(row), static_cast<int16_t>(col));
                        if (cmd) {
                            l->selected[k] = !l->selected[k];
                        } else if (shift && l->lastClickRow >= l->dataBounds.top && l->lastClickCol >= l->dataBounds.left) {
                            int r0 = std::min<int>(l->lastClickRow, row), r1 = std::max<int>(l->lastClickRow, row);
                            int c0 = std::min<int>(l->lastClickCol, col), c1 = std::max<int>(l->lastClickCol, col);
                            l->selected.clear();
                            for (int rr = r0; rr <= r1; ++rr) {
                                for (int cc = c0; cc <= c1; ++cc) {
                                    l->selected[makeKey(static_cast<int16_t>(rr), static_cast<int16_t>(cc))] = true;
                                }
                            }
                        } else {
                            if (l->lastClickRow == row && l->lastClickCol == col &&
                                (ticks_ - l->lastClickTick) <= 30u && l->lastClickTick != 0) {
                                isDblClick = true;
                            }
                            l->selected.clear();
                            l->selected[k] = true;
                        }
                        l->lastClickRow = static_cast<int16_t>(row);
                        l->lastClickCol = static_cast<int16_t>(col);
                        l->lastClickTick = ticks_;
                        syncListRecordToRam(*l);
                        if (l->doDraw) drawList(*l);
                    }
                }
            }
            mem_.write16(cpu_.a[7], isDblClick ? 0x0100 : 0x0000);
            return true;
        }
        case 0x001C: { // LClrCell(theCell:4, lHandle:4)
            uint32_t lh = cpu_.pop32();
            uint32_t cell = cpu_.pop32();
            if (auto* l = findListByHandle(lh)) {
                l->cells.erase(cell);
                if (l->doDraw) drawList(*l);
            }
            return true;
        }
        case 0x0020: { // LDelColumn(count:2, colNum:2, lHandle:4)
            uint32_t lh = cpu_.pop32();
            int16_t colNum = static_cast<int16_t>(cpu_.pop16());
            int16_t count  = static_cast<int16_t>(cpu_.pop16());
            if (auto* l = findListByHandle(lh)) {
                if (count == 0) {
                    l->dataBounds.right = l->dataBounds.left;
                    l->cells.clear();
                    l->selected.clear();
                } else if (count > 0) {
                    int16_t startC = std::clamp<int16_t>(colNum, l->dataBounds.left, l->dataBounds.right);
                    int16_t rem = std::min<int16_t>(count, static_cast<int16_t>(l->dataBounds.right - startC));
                    std::unordered_map<uint32_t, std::vector<uint8_t>> keptCells;
                    for (auto& kv : l->cells) {
                        int16_t r = keyRow(kv.first), c = keyCol(kv.first);
                        if (c >= startC && c < startC + rem) continue;
                        if (c >= startC + rem) c = static_cast<int16_t>(c - rem);
                        keptCells[makeKey(r, c)] = std::move(kv.second);
                    }
                    l->cells = std::move(keptCells);
                    std::unordered_map<uint32_t, bool> keptSel;
                    for (const auto& kv : l->selected) {
                        int16_t r = keyRow(kv.first), c = keyCol(kv.first);
                        if (c >= startC && c < startC + rem) continue;
                        if (c >= startC + rem) c = static_cast<int16_t>(c - rem);
                        keptSel[makeKey(r, c)] = kv.second;
                    }
                    l->selected = std::move(keptSel);
                    l->dataBounds.right = static_cast<int16_t>(l->dataBounds.right - rem);
                }
                clampListScroll(*l);
                syncListRecordToRam(*l);
                if (l->doDraw) drawList(*l);
            }
            return true;
        }
        case 0x0024: { // LDelRow(count:2, rowNum:2, lHandle:4)
            uint32_t lh = cpu_.pop32();
            int16_t rowNum = static_cast<int16_t>(cpu_.pop16());
            int16_t count  = static_cast<int16_t>(cpu_.pop16());
            if (auto* l = findListByHandle(lh)) {
                if (count == 0) {
                    l->dataBounds.bottom = l->dataBounds.top;
                    l->cells.clear();
                    l->selected.clear();
                } else if (count > 0) {
                    int16_t startR = std::clamp<int16_t>(rowNum, l->dataBounds.top, l->dataBounds.bottom);
                    int16_t rem = std::min<int16_t>(count, static_cast<int16_t>(l->dataBounds.bottom - startR));
                    std::unordered_map<uint32_t, std::vector<uint8_t>> keptCells;
                    for (auto& kv : l->cells) {
                        int16_t r = keyRow(kv.first), c = keyCol(kv.first);
                        if (r >= startR && r < startR + rem) continue;
                        if (r >= startR + rem) r = static_cast<int16_t>(r - rem);
                        keptCells[makeKey(r, c)] = std::move(kv.second);
                    }
                    l->cells = std::move(keptCells);
                    std::unordered_map<uint32_t, bool> keptSel;
                    for (const auto& kv : l->selected) {
                        int16_t r = keyRow(kv.first), c = keyCol(kv.first);
                        if (r >= startR && r < startR + rem) continue;
                        if (r >= startR + rem) r = static_cast<int16_t>(r - rem);
                        keptSel[makeKey(r, c)] = kv.second;
                    }
                    l->selected = std::move(keptSel);
                    l->dataBounds.bottom = static_cast<int16_t>(l->dataBounds.bottom - rem);
                }
                clampListScroll(*l);
                syncListRecordToRam(*l);
                if (l->doDraw) drawList(*l);
            }
            return true;
        }
        case 0x0028: { // LDispose(lHandle:4)
            uint32_t lh = cpu_.pop32() & 0x00FFFFFFu;
            if (auto* l = findListByHandle(lh); l && l->ldefHandle && !l->ldefFailed) {
                callListDefProc(*l, 3 /*lCloseMsg*/, false, nullptr, 0, 0, 0);
            }
            lists_.erase(std::remove_if(lists_.begin(), lists_.end(),
                                        [lh](const HLEList& l) { return (l.handle & 0x00FFFFFFu) == lh; }),
                         lists_.end());
            if (lh) mem_.disposeHandle(lh);
            return true;
        }
        case 0x002C: { // LDoDraw / LSetDrawingMode(drawIt:2, lHandle:4)
            uint32_t lh = cpu_.pop32();
            bool draw = (cpu_.pop16() & 0xFF00u) != 0;
            if (auto* l = findListByHandle(lh)) {
                l->doDraw = draw;
                syncListRecordToRam(*l);
            }
            return true;
        }
        case 0x0030: { // LDraw(theCell:4, lHandle:4)
            uint32_t lh = cpu_.pop32();
            cpu_.pop32();
            if (auto* l = findListByHandle(lh)) drawList(*l);
            return true;
        }
        case 0x0034: { // LFind(VAR offset:4, VAR len:4, theCell:4, lHandle:4)
            uint32_t lh = cpu_.pop32();
            uint32_t cell = cpu_.pop32();
            uint32_t lenP = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t offP = cpu_.pop32() & 0x00FFFFFFu;
            uint16_t len = 0;
            if (auto* l = findListByHandle(lh)) {
                auto it = l->cells.find(cell);
                if (it != l->cells.end()) len = static_cast<uint16_t>(std::min<size_t>(it->second.size(), 32767u));
            }
            if (offP) mem_.write16(offP, 0);
            if (lenP) mem_.write16(lenP, len);
            return true;
        }
        case 0x0038: { // LGetCell(dataPtr:4, VAR dataLen:4, theCell:4, lHandle:4)
            uint32_t lh = cpu_.pop32();
            uint32_t cell = cpu_.pop32();
            uint32_t lenPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t dataPtr = cpu_.pop32() & 0x00FFFFFFu;
            int16_t maxLen = lenPtr ? static_cast<int16_t>(mem_.read16(lenPtr)) : 0;
            int16_t copied = 0;
            if (auto* l = findListByHandle(lh)) {
                auto it = l->cells.find(cell);
                if (it != l->cells.end() && dataPtr && maxLen > 0) {
                    copied = static_cast<int16_t>(std::min<size_t>(static_cast<size_t>(maxLen), it->second.size()));
                    if (copied > 0) mem_.writeBytes(dataPtr, it->second.data(), static_cast<uint32_t>(copied));
                }
            }
            if (lenPtr) mem_.write16(lenPtr, static_cast<uint16_t>(copied));
            return true;
        }
        case 0x003C: { // LGetSelect(next:2, VAR theCell:4, lHandle:4) -> Boolean
            uint32_t lh = cpu_.pop32();
            uint32_t cellPtr = cpu_.pop32() & 0x00FFFFFFu;
            bool next = (cpu_.pop16() & 0xFF00u) != 0;
            bool found = false;
            if (auto* l = findListByHandle(lh); l && cellPtr) {
                MacPoint cur = mem_.readPoint(cellPtr);
                if (!next) {
                    auto sit = l->selected.find(makeKey(cur.v, cur.h));
                    found = (sit != l->selected.end() && sit->second);
                } else {
                    for (int r = std::max<int>(cur.v, l->dataBounds.top); r < l->dataBounds.bottom && !found; ++r) {
                        int cStart = (r == cur.v) ? std::max<int>(cur.h, l->dataBounds.left) : l->dataBounds.left;
                        for (int c = cStart; c < l->dataBounds.right; ++c) {
                            auto sit = l->selected.find(makeKey(static_cast<int16_t>(r), static_cast<int16_t>(c)));
                            if (sit != l->selected.end() && sit->second) {
                                mem_.writePoint(cellPtr, {static_cast<int16_t>(r), static_cast<int16_t>(c)});
                                found = true;
                                break;
                            }
                        }
                    }
                }
            }
            mem_.write16(cpu_.a[7], found ? 0x0100 : 0x0000);
            return true;
        }
        case 0x0040: { // LLastClick(lHandle:4) -> Cell(4)
            uint32_t lh = cpu_.pop32();
            uint32_t res = 0xFFFFFFFFu;
            if (auto* l = findListByHandle(lh)) {
                res = makeKey(l->lastClickRow, l->lastClickCol);
            }
            mem_.write32(cpu_.a[7], res);
            return true;
        }
        case 0x0044: { // LNew(rView:4, dataBounds:4, cSize:4, theProc:2, theWindow:4, drawIt:2, hasGrow:2, scrollH:2, scrollV:2) -> ListHandle(4)
            bool scrollV = (cpu_.pop16() & 0xFF00u) != 0;
            bool scrollH = (cpu_.pop16() & 0xFF00u) != 0;
            bool hasGrow = (cpu_.pop16() & 0xFF00u) != 0;
            bool drawIt  = (cpu_.pop16() & 0xFF00u) != 0;
            uint32_t winPtr = cpu_.pop32() & 0x00FFFFFFu;
            int16_t theProc = static_cast<int16_t>(cpu_.pop16());
            uint32_t cSize = cpu_.pop32();
            uint32_t dbPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t rvPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t lh = mem_.newHandle(108, true);
            HLEList l;
            l.handle = lh;
            l.windowPtr = winPtr;
            l.doDraw = drawIt;
            l.hasVScroll = scrollV;
            l.hasHScroll = scrollH;
            l.hasGrow = hasGrow;
            l.active = true;
            if (theProc != 0) {
                l.ldefHandle = loadResourceHandle(fourCC("LDEF"), theProc);
            }
            if (rvPtr) l.rView = mem_.readRect(rvPtr);
            if (dbPtr) l.dataBounds = mem_.readRect(dbPtr);
            l.cellSize.v = static_cast<int16_t>((cSize >> 16) & 0xFFFF);
            l.cellSize.h = static_cast<int16_t>(cSize & 0xFFFF);
            if (l.cellSize.v <= 0) l.cellSize.v = 16;
            if (l.cellSize.h <= 0) l.cellSize.h = static_cast<int16_t>(std::max(16, l.rView.width()));
            lists_.push_back(std::move(l));
            syncListRecordToRam(lists_.back());
            if (lists_.back().ldefHandle && !lists_.back().ldefFailed) {
                callListDefProc(lists_.back(), 0 /*lInitMsg*/, false, nullptr, 0, 0, 0);
            }
            if (lists_.back().doDraw) drawList(lists_.back());
            mem_.write32(cpu_.a[7], lh);
            return true;
        }
        case 0x0048: { // LNextCell(hNext:2, vNext:2, VAR theCell:4, lHandle:4) -> Boolean
            uint32_t lh = cpu_.pop32();
            uint32_t cellPtr = cpu_.pop32() & 0x00FFFFFFu;
            bool vNext = (cpu_.pop16() & 0xFF00u) != 0;
            bool hNext = (cpu_.pop16() & 0xFF00u) != 0;
            bool ok = false;
            if (auto* l = findListByHandle(lh); l && cellPtr) {
                MacPoint pt = mem_.readPoint(cellPtr);
                if (hNext && pt.h + 1 < l->dataBounds.right) {
                    pt.h++;
                    ok = true;
                } else if (vNext && pt.v + 1 < l->dataBounds.bottom) {
                    pt.v++;
                    if (hNext) pt.h = l->dataBounds.left;
                    ok = true;
                }
                if (ok) mem_.writePoint(cellPtr, pt);
            }
            mem_.write16(cpu_.a[7], ok ? 0x0100 : 0x0000);
            return true;
        }
        case 0x004C: { // LRect(VAR cellRect:4, theCell:4, lHandle:4)
            uint32_t lh = cpu_.pop32();
            uint32_t cell = cpu_.pop32();
            uint32_t rPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (auto* l = findListByHandle(lh); l && rPtr) {
                int16_t row = keyRow(cell);
                int16_t col = keyCol(cell);
                int16_t top  = static_cast<int16_t>(l->rView.top + (row - (l->dataBounds.top + l->scrollRow)) * l->cellSize.v);
                int16_t left = static_cast<int16_t>(l->rView.left + (col - (l->dataBounds.left + l->scrollCol)) * l->cellSize.h);
                mem_.writeRect(rPtr, {top, left, static_cast<int16_t>(top + l->cellSize.v), static_cast<int16_t>(left + l->cellSize.h)});
            }
            return true;
        }
        case 0x0050: { // LScroll(dCols:2, dRows:2, lHandle:4)
            uint32_t lh = cpu_.pop32();
            int16_t dRows = static_cast<int16_t>(cpu_.pop16());
            int16_t dCols = static_cast<int16_t>(cpu_.pop16());
            if (auto* l = findListByHandle(lh)) {
                l->scrollRow = static_cast<int16_t>(l->scrollRow + dRows);
                l->scrollCol = static_cast<int16_t>(l->scrollCol + dCols);
                clampListScroll(*l);
                syncListRecordToRam(*l);
                if (l->doDraw) drawList(*l);
            }
            return true;
        }
        case 0x0054: { // LSearch(dataPtr:4, dataLen:2, searchProc:4, VAR theCell:4, lHandle:4) -> Boolean
            uint32_t lh = cpu_.pop32();
            uint32_t cellPtr = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop32(); // searchProc
            int16_t dlen = static_cast<int16_t>(cpu_.pop16());
            uint32_t dptr = cpu_.pop32() & 0x00FFFFFFu;
            bool found = false;
            if (auto* l = findListByHandle(lh); l && cellPtr && dptr && dlen >= 0) {
                std::vector<uint8_t> needle(static_cast<size_t>(dlen));
                if (dlen > 0) mem_.readBytes(dptr, needle.data(), static_cast<uint32_t>(dlen));
                MacPoint start = mem_.readPoint(cellPtr);
                for (int r = std::max<int>(start.v, l->dataBounds.top); r < l->dataBounds.bottom && !found; ++r) {
                    int c0 = (r == start.v) ? std::max<int>(start.h, l->dataBounds.left) : l->dataBounds.left;
                    for (int c = c0; c < l->dataBounds.right; ++c) {
                        auto it = l->cells.find(makeKey(static_cast<int16_t>(r), static_cast<int16_t>(c)));
                        if (it != l->cells.end() && it->second == needle) {
                            mem_.writePoint(cellPtr, {static_cast<int16_t>(r), static_cast<int16_t>(c)});
                            found = true;
                            break;
                        }
                    }
                }
            }
            mem_.write16(cpu_.a[7], found ? 0x0100 : 0x0000);
            return true;
        }
        case 0x0058: { // LSetCell(dataPtr:4, dataLen:2, theCell:4, lHandle:4)
            uint32_t lh = cpu_.pop32();
            uint32_t cell = cpu_.pop32();
            int16_t dlen = static_cast<int16_t>(cpu_.pop16());
            uint32_t dptr = cpu_.pop32() & 0x00FFFFFFu;
            if (auto* l = findListByHandle(lh)) {
                std::vector<uint8_t> v;
                if (dptr && dlen > 0) {
                    v.resize(static_cast<size_t>(dlen));
                    mem_.readBytes(dptr, v.data(), static_cast<uint32_t>(dlen));
                }
                l->cells[cell] = std::move(v);
                if (l->doDraw) drawList(*l);
            }
            return true;
        }
        case 0x005C: { // LSetSelect(setIt:2, theCell:4, lHandle:4)
            uint32_t lh = cpu_.pop32();
            uint32_t cell = cpu_.pop32();
            bool setIt = (cpu_.pop16() & 0xFF00u) != 0;
            if (auto* l = findListByHandle(lh)) {
                l->selected[cell] = setIt;
                if (l->doDraw) drawList(*l);
            }
            return true;
        }
        case 0x0060: { // LSize(listW:2, listH:2, lHandle:4)
            uint32_t lh = cpu_.pop32();
            int16_t h = static_cast<int16_t>(cpu_.pop16());
            int16_t w = static_cast<int16_t>(cpu_.pop16());
            if (auto* l = findListByHandle(lh)) {
                l->rView.right = static_cast<int16_t>(l->rView.left + std::max<int16_t>(1, w));
                l->rView.bottom = static_cast<int16_t>(l->rView.top + std::max<int16_t>(1, h));
                clampListScroll(*l);
                syncListRecordToRam(*l);
                if (l->doDraw) drawList(*l);
            }
            return true;
        }
        case 0x0064: { // LUpdate(theRgn:4, lHandle:4)
            uint32_t lh = cpu_.pop32();
            cpu_.pop32(); // rgn
            if (auto* l = findListByHandle(lh)) drawList(*l);
            return true;
        }
        default:
            return false;
    }
}

bool Toolbox::handlePrGlue() {
    // Classic Mac OS 7.5.5 Printing Manager (_PrGlue / 0xA8FD):
    // 32-bit selector popped from stack; bits 8..15 = exact param bytes on stack!
    uint32_t sel = cpu_.pop32();
    uint32_t paramBytes = (sel >> 8) & 0xFFu;
    uint32_t spBase = cpu_.a[7];

    auto writeDefaultTPrint = [&](uint32_t hPrint) {
        if (!hPrint) return;
        if (mem_.getHandleSize(hPrint) < 120u) mem_.setHandleSize(hPrint, 120u);
        uint32_t p = mem_.derefHandle(hPrint) & 0x00FFFFFFu;
        if (!p || p + 120u > RAM_SIZE) return;
        mem_.zeroBytes(p, 120u);
        mem_.write16(p + 0, 3);                      // iPrVersion = 3
        // prInfo (+2, 14 bytes): iDev=0, iVRes=72, iHRes=72, rPage={0, 0, 730, 552}
        mem_.write16(p + 2, 0);
        mem_.write16(p + 4, 72);
        mem_.write16(p + 6, 72);
        mem_.writeRect(p + 8, {0, 0, 730, 552});
        // rPaper (+16, 8 bytes): US Letter 8.5" x 11" @ 72 dpi
        mem_.writeRect(p + 16, {-31, -30, 761, 582});
        // prStl (+24, 8 bytes): wDev=0x0300 (LaserWriter), iPageV=1320, iPageH=1020
        mem_.write16(p + 24, 0x0300);
        mem_.write16(p + 26, 1320);
        mem_.write16(p + 28, 1020);
        mem_.write8(p + 30, 0);
        mem_.write8(p + 31, 0);
        // prInfoPT (+32, 14 bytes): mirror prInfo
        mem_.write16(p + 32, 0);
        mem_.write16(p + 34, 72);
        mem_.write16(p + 36, 72);
        mem_.writeRect(p + 38, {0, 0, 730, 552});
        // prJob (+62, 16 bytes): iFstPage=1, iLstPage=9999, iCopies=1, bJDocLoop=0 (bDraftLoop), fFromUsr=1
        mem_.write16(p + 62, 1);
        mem_.write16(p + 64, 9999);
        mem_.write16(p + 66, 1);
        mem_.write8(p + 68, 0);
        mem_.write8(p + 69, 1);
    };

    switch (sel) {
        case 0xC8000000u: { // PrOpen()
            prOpen_ = true;
            prErr_ = 0;
            return true;
        }
        case 0xD0000000u: { // PrClose()
            prOpen_ = false;
            prErr_ = 0;
            return true;
        }
        case 0x80000000u: // PrDrvrOpen()
        case 0x88000000u: { // PrDrvrClose()
            prErr_ = 0;
            return true;
        }
        case 0x9A000000u: { // PrDrvrVers() -> int16
            mem_.write16(cpu_.a[7], 0x0075); // LaserWriter 7.5
            return true;
        }
        case 0xBA000000u: { // PrError() -> int16
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(prErr_));
            return true;
        }
        case 0xC0000200u: { // PrSetError(iErr:2)
            prErr_ = static_cast<int16_t>(cpu_.pop16());
            return true;
        }
        case 0x20040480u: { // PrintDefault(hPrint:4)
            uint32_t hPrint = cpu_.pop32() & 0x00FFFFFFu;
            writeDefaultTPrint(hPrint);
            prErr_ = 0;
            return true;
        }
        case 0x52040498u: { // PrValidate(hPrint:4) -> Boolean (true if record had to be defaulted/fixed)
            uint32_t hPrint = cpu_.pop32() & 0x00FFFFFFu;
            bool changed = false;
            if (hPrint) {
                uint32_t p = mem_.derefHandle(hPrint) & 0x00FFFFFFu;
                uint32_t sz = mem_.getHandleSize(hPrint);
                if (!p || sz < 120u || mem_.read16(p + 4) == 0 || mem_.read16(p + 6) == 0 ||
                    mem_.readRect(p + 8).empty()) {
                    writeDefaultTPrint(hPrint);
                    changed = true;
                }
            }
            prErr_ = 0;
            mem_.write16(cpu_.a[7], changed ? 0x0100 : 0x0000);
            return true;
        }
        case 0x2A040484u: // PrStlDialog(hPrint:4) -> Boolean
        case 0x32040488u: { // PrJobDialog(hPrint:4) -> Boolean
            uint32_t hPrint = cpu_.pop32() & 0x00FFFFFFu;
            bool accept = prDialogOverrideEnabled_ ? prDialogOverrideAccept_ : false;
            if (hPrint) {
                uint32_t p = mem_.derefHandle(hPrint) & 0x00FFFFFFu;
                if (!p || mem_.getHandleSize(hPrint) < 120u || mem_.readRect(p + 8).empty()) {
                    writeDefaultTPrint(hPrint);
                }
            }
            prErr_ = 0;
            mem_.write16(cpu_.a[7], accept ? 0x0100 : 0x0000);
            return true;
        }
        case 0x3C04040Cu: // PrStlInit(hPrint:4) -> TPPrDlg
        case 0x44040410u: { // PrJobInit(hPrint:4) -> TPPrDlg
            cpu_.pop32();
            prErr_ = 0;
            mem_.write32(cpu_.a[7], 0);
            return true;
        }
        case 0x4A040894u: { // PrDlgMain(hPrint:4, pDlgInit:4) -> Boolean
            cpu_.pop32();
            uint32_t hPrint = cpu_.pop32() & 0x00FFFFFFu;
            bool accept = prDialogOverrideEnabled_ ? prDialogOverrideAccept_ : false;
            if (hPrint && mem_.getHandleSize(hPrint) < 120u) writeDefaultTPrint(hPrint);
            prErr_ = 0;
            mem_.write16(cpu_.a[7], accept ? 0x0100 : 0x0000);
            return true;
        }
        case 0x5804089Cu: { // PrJobMerge(hPrintSrc:4, hPrintDst:4)
            uint32_t dstH = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t srcH = cpu_.pop32() & 0x00FFFFFFu;
            if (srcH && dstH && mem_.getHandleSize(srcH) >= 78u && mem_.getHandleSize(dstH) >= 78u) {
                uint32_t sp = mem_.derefHandle(srcH), dp = mem_.derefHandle(dstH);
                if (sp && dp) {
                    uint8_t jobBytes[16];
                    mem_.readBytes(sp + 62u, jobBytes, 16u);
                    mem_.writeBytes(dp + 62u, jobBytes, 16u);
                }
            }
            prErr_ = 0;
            return true;
        }
        case 0x04000C00u: { // PrOpenDoc(hPrint:4, pPrPort:4, pIOBuf:4) -> TPPrPort
            cpu_.pop32(); // pIOBuf
            uint32_t pPrPort = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t hPrint  = cpu_.pop32() & 0x00FFFFFFu;
            MacRect rPage = {0, 0, 730, 552};
            if (hPrint && mem_.getHandleSize(hPrint) >= 16u) {
                uint32_t hp = mem_.derefHandle(hPrint) & 0x00FFFFFFu;
                if (hp) {
                    MacRect rp = mem_.readRect(hp + 8u);
                    if (!rp.empty()) rPage = rp;
                }
            }
            bool owned = (pPrPort == 0);
            if (owned) pPrPort = mem_.newPtr(178, true);
            if (pPrPort) {
                initGrafPortStruct(pPrPort, rPage, rPage, false);
                prSavedPort_ = currentPort_;
                prActivePort_ = pPrPort;
                prOwnedPort_ = owned;
                prDocOpen_ = true;
                prPagesOpened_ = 0;
                prPagesClosed_ = 0;
                currentPort_ = pPrPort;
                if (qdGlobalsPtr_) mem_.write32(qdGlobalsPtr_, currentPort_);
                syncQuickDrawFromPort(currentPort_);
            }
            prErr_ = pPrPort ? 0 : -108;
            mem_.write32(cpu_.a[7], pPrPort);
            return true;
        }
        case 0x10000808u: { // PrOpenPage(pPrPort:4, pPageFrame:4)
            cpu_.pop32(); // pPageFrame
            uint32_t pPrPort = cpu_.pop32() & 0x00FFFFFFu;
            if (pPrPort) {
                currentPort_ = pPrPort;
                if (qdGlobalsPtr_) mem_.write32(qdGlobalsPtr_, currentPort_);
                syncQuickDrawFromPort(currentPort_);
            }
            prPagesOpened_++;
            prErr_ = 0;
            return true;
        }
        case 0x1800040Cu: { // PrClosePage(pPrPort:4)
            cpu_.pop32();
            prPagesClosed_++;
            prErr_ = 0;
            return true;
        }
        case 0x08000484u: { // PrCloseDoc(pPrPort:4)
            uint32_t pPrPort = cpu_.pop32() & 0x00FFFFFFu;
            if (prSavedPort_ && (currentPort_ & 0x00FFFFFFu) == pPrPort) {
                currentPort_ = prSavedPort_;
                if (qdGlobalsPtr_) mem_.write32(qdGlobalsPtr_, currentPort_);
                syncQuickDrawFromPort(currentPort_);
            }
            if (prOwnedPort_ && prActivePort_ == pPrPort && pPrPort != 0) {
                mem_.disposePtr(pPrPort);
            }
            prDocOpen_ = false;
            prActivePort_ = 0;
            prOwnedPort_ = false;
            prErr_ = 0;
            return true;
        }
        case 0x60051480u: { // PrPicFile(hPrint:4, pPrPort:4, pIOBuf:4, pDevBuf:4, VAR prStatus:4)
            uint32_t statusPtr = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop32(); // pDevBuf
            cpu_.pop32(); // pIOBuf
            uint32_t pPrPort = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t hPrint  = cpu_.pop32() & 0x00FFFFFFu;
            if (statusPtr && statusPtr + 26u <= RAM_SIZE) {
                uint16_t pages = static_cast<uint16_t>(std::max(1, prPagesClosed_));
                mem_.write16(statusPtr + 0, pages); // iTotPages
                mem_.write16(statusPtr + 2, pages); // iCurPage
                mem_.write16(statusPtr + 4, 1);     // iTotCopies
                mem_.write16(statusPtr + 6, 1);     // iCurCopy
                mem_.write16(statusPtr + 8, 1);     // iTotBands
                mem_.write16(statusPtr + 10, 1);    // iCurBand
                mem_.write8(statusPtr + 12, 0);     // fPgDirty
                mem_.write8(statusPtr + 13, 0);     // fImaging
                mem_.write32(statusPtr + 14, hPrint);
                mem_.write32(statusPtr + 18, pPrPort);
                mem_.write16(statusPtr + 22, 0);    // iError
                mem_.write16(statusPtr + 24, 0);    // lReserved
            }
            prErr_ = 0;
            return true;
        }
        case 0x70070480u: { // PrGeneral(pData:4)
            uint32_t pData = cpu_.pop32() & 0x00FFFFFFu;
            if (pData && pData + 8u <= RAM_SIZE) {
                int16_t opCode = static_cast<int16_t>(mem_.read16(pData + 0));
                mem_.write16(pData + 2, 0); // iError = noErr
                if (opCode == 4 /*getRslDataOp*/ && pData + 28u <= RAM_SIZE) {
                    mem_.write16(pData + 8, 0);   // iRslRecCnt = 0 / discrete
                    mem_.write16(pData + 10, 72); // rgRslRec[0].iXRsl = 72
                    mem_.write16(pData + 12, 72); // rgRslRec[0].iYRsl = 72
                }
            }
            prErr_ = 0;
            return true;
        }
        default: {
            cpu_.a[7] = spBase + paramBytes;
            prErr_ = 0;
            return true;
        }
    }
}

void Toolbox::initBuiltinComponents() {
    components_.clear();
    componentInstances_.clear();
    nextComponentId_ = 0x00010001u;
    nextComponentInstId_ = 0x00020001u;
    componentListModSeed_ = 1;

    components_.reserve(8);
    auto addBuiltin = [&](uint32_t type, uint32_t subType, uint32_t mfr,
                          int32_t ver, const char* name, const char* info) {
        MacComponentRecord rec;
        rec.id = nextComponentId_++;
        rec.type = type;
        rec.subType = subType;
        rec.manufacturer = mfr;
        rec.version = ver;
        rec.name = name;
        rec.info = info;
        rec.builtin = true;
        components_.push_back(std::move(rec));
    };
    addBuiltin(fourCC("sift"), fourCC("mixr"), fourCC("appl"), 0x00030000,
               "ClassicMac Sound Mixer", "Mac OS 7.5.5 Sound Manager Mixer Component");
    addBuiltin(fourCC("sdec"), fourCC("MAC3"), fourCC("appl"), 0x00030000,
               "MACE 3:1 Decompressor", "Mac OS 7.5.5 MACE Sound Decompressor");
    addBuiltin(fourCC("cpkr"), fourCC("std "), fourCC("appl"), 0x00020000,
               "ClassicMac Color Picker", "Mac OS 7.5.5 Standard Color Picker");
    addBuiltin(fourCC("imdc"), fourCC("raw "), fourCC("appl"), 0x00020000,
               "QuickDraw Raw Codec", "ClassicMac QuickDraw Image Decompressor");
    addBuiltin(fourCC("ttsc"), fourCC("gala"), fourCC("appl"), 0x00010500,
               "MacinTalk", "Mac OS 7.5.5 MacinTalk Speech Synthesizer");
}

bool Toolbox::handleComponentDispatch() {
    // Classic Mac OS 7.5.5 Component Manager (_ComponentDispatch / 0xA82A):
    // D0.W = selector (positive 1..0x21 for Component Manager calls; negative -3/-4 for component calls!)
    int16_t sel = static_cast<int16_t>(cpu_.d[0] & 0xFFFFu);
    constexpr int16_t kInvalidComponentID = -3000;
    constexpr int16_t kBadComponentInstance = static_cast<int16_t>(0x80008001u & 0xFFFFu); // -32767
    constexpr int16_t kBadComponentSelector = static_cast<int16_t>(0x80008002u & 0xFFFFu); // -32766

    auto matchesDesc = [&](const MacComponentRecord& c, uint32_t descPtr) -> bool {
        if (!descPtr || descPtr + 20u > RAM_SIZE) return true;
        uint32_t wantType = mem_.read32(descPtr + 0);
        uint32_t wantSub  = mem_.read32(descPtr + 4);
        uint32_t wantMfr  = mem_.read32(descPtr + 8);
        uint32_t wantFlg  = mem_.read32(descPtr + 12);
        uint32_t wantMask = mem_.read32(descPtr + 16);
        if (wantType != 0 && c.type != wantType) return false;
        if (wantSub  != 0 && c.subType != wantSub) return false;
        if (wantMfr  != 0 && c.manufacturer != wantMfr) return false;
        if (wantMask != 0 && (c.flags & wantMask) != (wantFlg & wantMask)) return false;
        return true;
    };
    auto findComponent = [&](uint32_t id) -> MacComponentRecord* {
        for (auto& c : components_) {
            if (c.id == id) return &c;
        }
        return nullptr;
    };
    auto findInstance = [&](uint32_t id) -> MacComponentInstance* {
        for (auto& inst : componentInstances_) {
            if (inst.id == id) return &inst;
        }
        return nullptr;
    };

    switch (sel) {
        case 0x0001: { // RegisterComponent(cd*, entryPoint, global, nameH, infoH, iconH) -> Component
            cpu_.pop32(); // iconH
            uint32_t infoH  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t nameH  = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop16(); // global
            uint32_t entry  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t cdPtr  = cpu_.pop32() & 0x00FFFFFFu;
            MacComponentRecord rec;
            rec.id = nextComponentId_++;
            rec.entryPoint = entry;
            if (cdPtr && cdPtr + 20u <= RAM_SIZE) {
                rec.type         = mem_.read32(cdPtr + 0);
                rec.subType      = mem_.read32(cdPtr + 4);
                rec.manufacturer = mem_.read32(cdPtr + 8);
                rec.flags        = mem_.read32(cdPtr + 12);
                rec.flagsMask    = mem_.read32(cdPtr + 16);
            }
            if (nameH) {
                uint32_t p = mem_.derefHandle(nameH);
                if (p) rec.name = mem_.readPString(p);
            }
            if (infoH) {
                uint32_t p = mem_.derefHandle(infoH);
                if (p) rec.info = mem_.readPString(p);
            }
            uint32_t id = rec.id;
            components_.push_back(std::move(rec));
            componentListModSeed_++;
            mem_.write32(cpu_.a[7], id);
            return true;
        }
        case 0x0002: { // UnregisterComponent(aComponent) -> OSErr
            uint32_t cid = cpu_.pop32();
            int16_t err = kInvalidComponentID;
            for (auto it = components_.begin(); it != components_.end(); ++it) {
                if (it->id == cid) {
                    components_.erase(it);
                    componentListModSeed_++;
                    err = 0;
                    break;
                }
            }
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
            return true;
        }
        case 0x0003: { // CountComponents(looking: ComponentDescription*) -> long
            uint32_t cdPtr = cpu_.pop32() & 0x00FFFFFFu;
            int32_t cnt = 0;
            for (const auto& c : components_) {
                if (matchesDesc(c, cdPtr)) cnt++;
            }
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(cnt));
            return true;
        }
        case 0x0004: { // FindNextComponent(aComponent, looking: ComponentDescription*) -> Component
            uint32_t cdPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t prevId = cpu_.pop32();
            size_t startIdx = 0;
            if (prevId != 0) {
                startIdx = components_.size();
                for (size_t i = 0; i < components_.size(); ++i) {
                    if (components_[i].id == prevId) { startIdx = i + 1; break; }
                }
            }
            uint32_t foundId = 0;
            for (size_t i = startIdx; i < components_.size(); ++i) {
                if (matchesDesc(components_[i], cdPtr)) {
                    foundId = components_[i].id;
                    break;
                }
            }
            mem_.write32(cpu_.a[7], foundId);
            return true;
        }
        case 0x0005: { // GetComponentInfo(aComponent, cd*, nameH, infoH, iconH) -> OSErr
            cpu_.pop32(); // iconH
            uint32_t infoH = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t nameH = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t cdPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t cid   = cpu_.pop32();
            // Accept either Component ID or ComponentInstance ID (Inside Macintosh!)
            if (auto* inst = findInstance(cid)) cid = inst->componentId;
            int16_t err = kInvalidComponentID;
            if (auto* c = findComponent(cid)) {
                if (cdPtr && cdPtr + 20u <= RAM_SIZE) {
                    mem_.write32(cdPtr + 0, c->type);
                    mem_.write32(cdPtr + 4, c->subType);
                    mem_.write32(cdPtr + 8, c->manufacturer);
                    mem_.write32(cdPtr + 12, c->flags);
                    mem_.write32(cdPtr + 16, c->flagsMask);
                }
                auto writeStrHandle = [&](uint32_t h, const std::string& s) {
                    if (!h) return;
                    size_t n = std::min<size_t>(s.size(), 255u);
                    if (mem_.setHandleSize(h, static_cast<uint32_t>(n + 1u))) {
                        uint32_t p = mem_.derefHandle(h);
                        if (p) mem_.writePString(p, s, 255);
                    }
                };
                writeStrHandle(nameH, c->name);
                writeStrHandle(infoH, c->info);
                err = 0;
            }
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
            return true;
        }
        case 0x0006: { // GetComponentListModSeed() -> long
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(componentListModSeed_));
            return true;
        }
        case 0x0007: { // OpenComponent(aComponent) -> ComponentInstance
            uint32_t cid = cpu_.pop32();
            uint32_t instId = 0;
            if (findComponent(cid)) {
                MacComponentInstance inst;
                inst.id = nextComponentInstId_++;
                inst.componentId = cid;
                inst.a5 = cpu_.a[5];
                instId = inst.id;
                componentInstances_.push_back(inst);
            }
            mem_.write32(cpu_.a[7], instId);
            return true;
        }
        case 0x0008: { // CloseComponent(aComponentInstance) -> OSErr
            uint32_t instId = cpu_.pop32();
            int16_t err = kBadComponentInstance;
            for (auto it = componentInstances_.begin(); it != componentInstances_.end(); ++it) {
                if (it->id == instId) {
                    componentInstances_.erase(it);
                    err = 0;
                    break;
                }
            }
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
            return true;
        }
        case 0x000A: { // GetComponentInstanceError(ci) -> OSErr
            uint32_t instId = cpu_.pop32();
            int16_t err = kBadComponentInstance;
            if (auto* inst = findInstance(instId)) {
                err = inst->lastError;
                inst->lastError = 0;
            }
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
            return true;
        }
        case 0x000B: { // SetComponentInstanceError(ci, theError)
            int16_t err = static_cast<int16_t>(cpu_.pop16());
            uint32_t instId = cpu_.pop32();
            if (auto* inst = findInstance(instId)) inst->lastError = err;
            return true;
        }
        case 0x000C: { // GetComponentInstanceStorage(ci) -> Handle
            uint32_t instId = cpu_.pop32();
            auto* inst = findInstance(instId);
            mem_.write32(cpu_.a[7], inst ? inst->storageHandle : 0u);
            return true;
        }
        case 0x000D: { // SetComponentInstanceStorage(ci, theStorage)
            uint32_t h = cpu_.pop32();
            uint32_t instId = cpu_.pop32();
            if (auto* inst = findInstance(instId)) inst->storageHandle = h;
            return true;
        }
        case 0x000E: { // GetComponentInstanceA5(ci) -> long
            uint32_t instId = cpu_.pop32();
            auto* inst = findInstance(instId);
            mem_.write32(cpu_.a[7], inst ? inst->a5 : 0u);
            return true;
        }
        case 0x000F: { // SetComponentInstanceA5(ci, theA5)
            uint32_t a5v = cpu_.pop32();
            uint32_t instId = cpu_.pop32();
            if (auto* inst = findInstance(instId)) inst->a5 = a5v;
            return true;
        }
        case 0x0010: { // GetComponentRefcon(aComponent) -> long
            uint32_t cid = cpu_.pop32();
            auto* c = findComponent(cid);
            mem_.write32(cpu_.a[7], c ? static_cast<uint32_t>(c->refCon) : 0u);
            return true;
        }
        case 0x0011: { // SetComponentRefcon(aComponent, theRefcon)
            int32_t rc = static_cast<int32_t>(cpu_.pop32());
            uint32_t cid = cpu_.pop32();
            if (auto* c = findComponent(cid)) c->refCon = rc;
            return true;
        }
        case 0x0013: { // CountComponentInstances(aComponent) -> long
            uint32_t cid = cpu_.pop32();
            int32_t cnt = 0;
            for (const auto& inst : componentInstances_) {
                if (inst.componentId == cid) cnt++;
            }
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(cnt));
            return true;
        }
        case 0x0021: { // OpenDefaultComponent(componentType, componentSubType) -> ComponentInstance
            uint32_t subType = cpu_.pop32();
            uint32_t type    = cpu_.pop32();
            uint32_t instId = 0;
            for (const auto& c : components_) {
                if ((type == 0 || c.type == type) && (subType == 0 || c.subType == subType)) {
                    MacComponentInstance inst;
                    inst.id = nextComponentInstId_++;
                    inst.componentId = c.id;
                    inst.a5 = cpu_.a[5];
                    instId = inst.id;
                    componentInstances_.push_back(inst);
                    break;
                }
            }
            mem_.write32(cpu_.a[7], instId);
            return true;
        }
        case -3: { // ComponentFunctionImplemented(ci, ftnNumber) -> long (kComponentCanDoSelect = 0xFFFD)
            int16_t ftn = static_cast<int16_t>(cpu_.pop16());
            uint32_t instId = cpu_.pop32();
            int32_t ok = 0;
            if (auto* inst = findInstance(instId)) {
                if (findComponent(inst->componentId)) {
                    // Built-in standard selectors: Open(-1), Close(-2), CanDo(-3), Version(-4)
                    ok = (ftn >= -4 && ftn <= -1) ? 1 : 0;
                }
            }
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(ok));
            return true;
        }
        case -4: { // GetComponentVersion(ci) -> long (kComponentVersionSelect = 0xFFFC)
            uint32_t instId = cpu_.pop32();
            int32_t ver = 0;
            if (auto* inst = findInstance(instId)) {
                if (auto* c = findComponent(inst->componentId)) ver = c->version;
            }
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(ver));
            return true;
        }
        default: {
            // Unhandled component-specific call: pop (paramSize + 4 bytes ci) from D0 high word
            uint32_t pBytes = ((cpu_.d[0] >> 16) & 0xFFFFu);
            if (sel < 0) cpu_.a[7] += pBytes + 4u;
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(static_cast<int32_t>(kBadComponentSelector)));
            return true;
        }
    }
}

bool Toolbox::handleAppleEvents() {
    // _Pack8 (0xA816): D0.W high byte = param word count; low byte = selector; ALL return OSErr(2)!
    // AEPutKeyPtr/AEPutKeyDesc/AEGetKeyPtr/AEGetKeyDesc/AEDeleteKeyDesc/AESizeOfKeyDesc are macros
    // sharing the AEPutParam*/AEGetParam*/AEDeleteParam/AESizeOfParam selectors (records are keyed lists).
    uint16_t d0 = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
    uint32_t paramBytes = ((d0 >> 8) & 0xFFu) * 2u;
    uint8_t sel = static_cast<uint8_t>(d0 & 0xFFu);
    constexpr int16_t kErrAECoercionFail    = -1700;
    constexpr int16_t kErrAEDescNotFound    = -1701;
    constexpr int16_t kErrAEWrongDataType   = -1703;
    constexpr int16_t kErrAENotAEDesc       = -1704;
    constexpr int16_t kErrAENotAppleEvent   = -1707;
    constexpr int16_t kErrAEEventNotHandled = -1708;
    constexpr int16_t kErrAEHandlerNotFound = -1717;
    constexpr int16_t kErrAEIllegalIndex    = -1719;
    const uint32_t kWild = fourCC("****");
    const uint32_t kNull = fourCC("null");
    const uint32_t kAevt = fourCC("aevt");

    auto readDescHandle = [&](uint32_t descPtr) -> uint32_t {
        if (!descPtr || descPtr + 8u > RAM_SIZE) return 0;
        return mem_.read32(descPtr + 4) & 0x00FFFFFFu;
    };
    auto writeDesc = [&](uint32_t descPtr, uint32_t type, uint32_t handle) {
        if (descPtr && descPtr + 8u <= RAM_SIZE) {
            mem_.write32(descPtr + 0, type);
            mem_.write32(descPtr + 4, handle);
        }
    };
    auto result = [&](int16_t err) -> bool {
        mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
        return true;
    };
    auto findStore = [&](uint32_t descPtr) -> AEDescStore* {
        uint32_t h = readDescHandle(descPtr);
        if (!h) return nullptr;
        auto it = aeDescs_.find(h);
        return it == aeDescs_.end() ? nullptr : &it->second;
    };
    auto readGuestBytes = [&](uint32_t ptr, int32_t size, std::vector<uint8_t>& out) {
        out.clear();
        if (size > 0 && size <= 0x01000000 && ptr && ptr + static_cast<uint32_t>(size) <= RAM_SIZE) {
            out.resize(static_cast<size_t>(size));
            mem_.readBytes(ptr, out.data(), out.size());
        }
    };
    auto be16v = [](uint16_t v) { return std::vector<uint8_t>{static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)}; };
    auto be32v = [](uint32_t v) {
        return std::vector<uint8_t>{static_cast<uint8_t>(v >> 24), static_cast<uint8_t>(v >> 16),
                                    static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v)};
    };
    // Item data as desiredType (with built-in coercion)
    auto itemDataAs = [&](const AEDescItem& item, uint32_t desiredType, uint32_t& outType,
                          std::vector<uint8_t>& out) -> int16_t {
        if (desiredType == 0 || desiredType == kWild || desiredType == item.descType) {
            outType = item.descType;
            out = item.data;
            return 0;
        }
        if (item.childHandle) return kErrAECoercionFail;
        if (!coerceAEData(item.descType, item.data, desiredType, out)) return kErrAECoercionFail;
        outType = desiredType;
        return 0;
    };
    auto writePtrResult = [&](uint32_t typeCodePtr, uint32_t dataPtr, int32_t maxSize, uint32_t actualSzPtr,
                              uint32_t type, const std::vector<uint8_t>& data) {
        if (typeCodePtr) mem_.write32(typeCodePtr, type);
        if (actualSzPtr) mem_.write32(actualSzPtr, static_cast<uint32_t>(data.size()));
        if (dataPtr && maxSize > 0 && !data.empty()) {
            size_t n = std::min<size_t>(static_cast<size_t>(maxSize), data.size());
            if (dataPtr + n <= RAM_SIZE) mem_.writeBytes(dataPtr, data.data(), n);
        }
    };
    auto descFromItemAs = [&](const AEDescItem& item, uint32_t desiredType, uint32_t resPtr) -> int16_t {
        if (item.childHandle && aeDescs_.count(item.childHandle)) {
            const AEDescStore& child = aeDescs_[item.childHandle];
            bool ok = desiredType == 0 || desiredType == kWild || desiredType == item.descType ||
                      (child.isList && desiredType == fourCC("list")) ||
                      (child.isRecord && desiredType == fourCC("reco"));
            if (!ok) return kErrAECoercionFail;
            writeDesc(resPtr, item.descType, cloneAEDescHandle(item.childHandle));
            return 0;
        }
        uint32_t t = 0;
        std::vector<uint8_t> d;
        int16_t e = itemDataAs(item, desiredType, t, d);
        if (e) return e;
        AEDescStore s;
        s.descType = t;
        s.rawData = std::move(d);
        writeDesc(resPtr, t, createAEDescHandle(s));
        return 0;
    };
    auto findKeyIdx = [](const std::vector<AEDescItem>& v, uint32_t kw) -> int {
        for (size_t i = 0; i < v.size(); ++i) if (v[i].keyword == kw) return static_cast<int>(i);
        return -1;
    };
    // NOTE: the store pointer may be invalidated by createAEDescHandle (rehash) -> re-find by handle.
    auto putKeyed = [&](uint32_t storeH, AEDescItem item, bool attr) -> int16_t {
        auto it = aeDescs_.find(storeH);
        if (it == aeDescs_.end()) { if (item.childHandle) disposeAEDescRecursive(item.childHandle); return kErrAENotAEDesc; }
        auto& vec = attr ? it->second.attrs : it->second.items;
        int idx = findKeyIdx(vec, item.keyword);
        uint32_t oldChild = 0;
        if (idx >= 0) {
            oldChild = vec[static_cast<size_t>(idx)].childHandle;
            vec[static_cast<size_t>(idx)] = std::move(item);
        } else {
            vec.push_back(std::move(item));
        }
        if (oldChild) disposeAEDescRecursive(oldChild);
        return 0;
    };
    auto putIndexed = [&](uint32_t storeH, int32_t index, AEDescItem item) -> int16_t {
        auto it = aeDescs_.find(storeH);
        if (it == aeDescs_.end()) { if (item.childHandle) disposeAEDescRecursive(item.childHandle); return kErrAENotAEDesc; }
        if (!it->second.isList && !it->second.isRecord) {
            if (item.childHandle) disposeAEDescRecursive(item.childHandle);
            return kErrAEWrongDataType;
        }
        auto& vec = it->second.items;
        uint32_t oldChild = 0;
        if (index <= 0 || static_cast<size_t>(index) > vec.size()) {
            vec.push_back(std::move(item));
        } else {
            auto& slot = vec[static_cast<size_t>(index - 1)];
            oldChild = slot.childHandle;
            if (it->second.isRecord) item.keyword = slot.keyword;
            slot = std::move(item);
        }
        if (oldChild) disposeAEDescRecursive(oldChild);
        return 0;
    };
    // Built-in AppleEvent attributes (keyEventClassAttr 'evcl', keyEventIDAttr 'evid', keyReturnIDAttr 'rtid',
    // keyTransactionIDAttr 'tran', keyAddressAttr 'addr', keyEventSourceAttr 'esrc', keyInteractLevelAttr 'inte')
    auto getAttr = [&](const AEDescStore& s, uint32_t kw, AEDescItem& out) -> bool {
        int idx = findKeyIdx(s.attrs, kw);
        if (idx >= 0) { out = s.attrs[static_cast<size_t>(idx)]; out.childHandle = 0; return true; }
        out = AEDescItem{};
        out.keyword = kw;
        if (kw == fourCC("evcl")) { out.descType = fourCC("type"); out.data = be32v(s.eventClass); return true; }
        if (kw == fourCC("evid")) { out.descType = fourCC("type"); out.data = be32v(s.eventID); return true; }
        if (kw == fourCC("rtid")) { out.descType = fourCC("shor"); out.data = be16v(static_cast<uint16_t>(s.returnID)); return true; }
        if (kw == fourCC("tran")) { out.descType = fourCC("long"); out.data = be32v(static_cast<uint32_t>(s.transactionID)); return true; }
        if (kw == fourCC("addr")) { out.descType = fourCC("psn "); out.data = {0, 0, 0, 0, 0, 0, 0, 2}; return true; } // kCurrentProcess
        if (kw == fourCC("esrc")) { out.descType = fourCC("shor"); out.data = be16v(1); return true; } // kAESameProcess
        if (kw == fourCC("inte")) { out.descType = fourCC("enum"); out.data = be32v(fourCC("nint")); return true; }
        return false;
    };

    switch (sel) {
        case 0x00: { // AEInstallSpecialHandler(functionClass, handler, isSys) -> OSErr (10B)
            bool isSys       = (cpu_.pop16() & 0xFF00u) != 0;
            uint32_t proc    = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t fnClass = cpu_.pop32();
            bool updated = false;
            for (auto& e : aeSpecialHandlers_) {
                if (e.functionClass == fnClass && e.isSys == isSys) { e.proc = proc; updated = true; break; }
            }
            if (!updated) aeSpecialHandlers_.push_back({fnClass, proc, isSys});
            return result(0);
        }
        case 0x01: { // AERemoveSpecialHandler(functionClass, handler, isSys) -> OSErr (10B)
            bool isSys       = (cpu_.pop16() & 0xFF00u) != 0;
            uint32_t proc    = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t fnClass = cpu_.pop32();
            for (auto it = aeSpecialHandlers_.begin(); it != aeSpecialHandlers_.end(); ++it) {
                if (it->functionClass == fnClass && it->isSys == isSys && (proc == 0 || it->proc == proc)) {
                    aeSpecialHandlers_.erase(it);
                    return result(0);
                }
            }
            return result(kErrAEHandlerNotFound);
        }
        case 0x2D: { // AEGetSpecialHandler(functionClass, VAR handler, isSys) -> OSErr (10B)
            bool isSys          = (cpu_.pop16() & 0xFF00u) != 0;
            uint32_t handlerPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t fnClass    = cpu_.pop32();
            for (const auto& e : aeSpecialHandlers_) {
                if (e.functionClass == fnClass && e.isSys == isSys) {
                    if (handlerPtr) mem_.write32(handlerPtr, e.proc);
                    return result(0);
                }
            }
            if (handlerPtr) mem_.write32(handlerPtr, 0);
            return result(kErrAEHandlerNotFound);
        }
        case 0x02: { // AECoercePtr(typeCode, dataPtr, dataSize, toType, VAR result) -> OSErr (20B)
            uint32_t resPtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t toType   = cpu_.pop32();
            int32_t  dataSize = static_cast<int32_t>(cpu_.pop32());
            uint32_t dataPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t typeCode = cpu_.pop32();
            AEDescItem item;
            item.descType = typeCode;
            readGuestBytes(dataPtr, dataSize, item.data);
            int16_t err = descFromItemAs(item, toType, resPtr);
            if (err) writeDesc(resPtr, kNull, 0);
            return result(err);
        }
        case 0x03: { // AECoerceDesc(theAEDesc, toType, VAR result) -> OSErr (12B)
            uint32_t resPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t toType  = cpu_.pop32();
            uint32_t descPtr = cpu_.pop32() & 0x00FFFFFFu;
            AEDescItem item;
            if (!readAEDescItem(descPtr, item)) { writeDesc(resPtr, kNull, 0); return result(kErrAENotAEDesc); }
            int16_t err = descFromItemAs(item, toType, resPtr);
            if (item.childHandle) disposeAEDescRecursive(item.childHandle);
            if (err) writeDesc(resPtr, kNull, 0);
            return result(err);
        }
        case 0x04: { // AEDisposeDesc(theAEDesc) -> OSErr (4B)
            uint32_t descPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (descPtr && descPtr + 8u <= RAM_SIZE) {
                uint32_t h = readDescHandle(descPtr);
                if (h) disposeAEDescRecursive(h);
                writeDesc(descPtr, kNull, 0);
            }
            return result(0);
        }
        case 0x05: { // AEDuplicateDesc(theAEDesc, VAR result) -> OSErr (8B)
            uint32_t resPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t descPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (!descPtr || descPtr + 8u > RAM_SIZE) { writeDesc(resPtr, kNull, 0); return result(kErrAENotAEDesc); }
            uint32_t type = mem_.read32(descPtr);
            uint32_t h = readDescHandle(descPtr);
            if (!h) { writeDesc(resPtr, type, 0); return result(0); }
            if (aeDescs_.count(h)) { writeDesc(resPtr, type, cloneAEDescHandle(h)); return result(0); }
            AEDescItem item;
            readAEDescItem(descPtr, item);
            writeDesc(resPtr, type, makeAEDescHandleFromItem(item));
            return result(0);
        }
        case 0x06: { // AECreateList(factoringPtr, factoredSize, isRecord, VAR resultList) -> OSErr (14B)
            uint32_t resPtr = cpu_.pop32() & 0x00FFFFFFu;
            bool isRecord   = (cpu_.pop16() & 0xFF00u) != 0;
            cpu_.pop32(); // factoredSize
            cpu_.pop32(); // factoringPtr
            AEDescStore s;
            s.descType = isRecord ? fourCC("reco") : fourCC("list");
            s.isList = !isRecord;
            s.isRecord = isRecord;
            uint32_t h = createAEDescHandle(s);
            writeDesc(resPtr, s.descType, h);
            return result(0);
        }
        case 0x07: { // AECountItems(theAEDescList, VAR theCount) -> OSErr (8B)
            uint32_t countPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t listPtr  = cpu_.pop32() & 0x00FFFFFFu;
            AEDescStore* s = findStore(listPtr);
            if (countPtr) mem_.write32(countPtr, s ? static_cast<uint32_t>(s->items.size()) : 0u);
            if (!s) return result(kErrAENotAEDesc);
            return result((s->isList || s->isRecord) ? 0 : kErrAEWrongDataType);
        }
        case 0x08: { // AEPutPtr(list, index, typeCode, dataPtr, dataSize) -> OSErr (20B)
            int32_t  dataSize = static_cast<int32_t>(cpu_.pop32());
            uint32_t dataPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t typeCode = cpu_.pop32();
            int32_t  index    = static_cast<int32_t>(cpu_.pop32());
            uint32_t listPtr  = cpu_.pop32() & 0x00FFFFFFu;
            AEDescItem item;
            item.descType = typeCode;
            readGuestBytes(dataPtr, dataSize, item.data);
            return result(putIndexed(readDescHandle(listPtr), index, std::move(item)));
        }
        case 0x09: { // AEPutDesc(list, index, theAEDesc) -> OSErr (12B)
            uint32_t descPtr = cpu_.pop32() & 0x00FFFFFFu;
            int32_t  index   = static_cast<int32_t>(cpu_.pop32());
            uint32_t listPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t listH = readDescHandle(listPtr);
            if (!aeDescs_.count(listH)) return result(kErrAENotAEDesc);
            AEDescItem item;
            if (!readAEDescItem(descPtr, item)) return result(kErrAENotAEDesc);
            return result(putIndexed(listH, index, std::move(item)));
        }
        case 0x0A: { // AEGetNthPtr(list, index, desiredType, VAR kw, VAR typeCode, dataPtr, maxSize, VAR actualSize) -> OSErr (32B)
            uint32_t actualSzPtr = cpu_.pop32() & 0x00FFFFFFu;
            int32_t  maxSize     = static_cast<int32_t>(cpu_.pop32());
            uint32_t dataPtr     = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t typeCodePtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t kwPtr       = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t desiredType = cpu_.pop32();
            int32_t  index       = static_cast<int32_t>(cpu_.pop32()); // 1-based!
            uint32_t listPtr     = cpu_.pop32() & 0x00FFFFFFu;
            AEDescStore* s = findStore(listPtr);
            if (!s) return result(kErrAENotAEDesc);
            if (index < 1 || static_cast<size_t>(index) > s->items.size()) return result(kErrAEIllegalIndex);
            const AEDescItem& item = s->items[static_cast<size_t>(index - 1)];
            if (kwPtr) mem_.write32(kwPtr, item.keyword ? item.keyword : kWild);
            uint32_t t = 0;
            std::vector<uint8_t> d;
            int16_t err = itemDataAs(item, desiredType, t, d);
            if (err) return result(err);
            writePtrResult(typeCodePtr, dataPtr, maxSize, actualSzPtr, t, d);
            return result(0);
        }
        case 0x0B: { // AEGetNthDesc(list, index, desiredType, VAR kw, VAR result) -> OSErr (20B)
            uint32_t resPtr      = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t kwPtr       = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t desiredType = cpu_.pop32();
            int32_t  index       = static_cast<int32_t>(cpu_.pop32());
            uint32_t listPtr     = cpu_.pop32() & 0x00FFFFFFu;
            AEDescStore* s = findStore(listPtr);
            if (!s) { writeDesc(resPtr, kNull, 0); return result(kErrAENotAEDesc); }
            if (index < 1 || static_cast<size_t>(index) > s->items.size()) {
                writeDesc(resPtr, kNull, 0);
                return result(kErrAEIllegalIndex);
            }
            AEDescItem item = s->items[static_cast<size_t>(index - 1)]; // copy: descFromItemAs may rehash
            if (kwPtr) mem_.write32(kwPtr, item.keyword ? item.keyword : kWild);
            int16_t err = descFromItemAs(item, desiredType, resPtr);
            if (err) writeDesc(resPtr, kNull, 0);
            return result(err);
        }
        case 0x2A: { // AESizeOfNthItem(list, index, VAR typeCode, VAR dataSize) -> OSErr (16B)
            uint32_t szPtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t typePtr = cpu_.pop32() & 0x00FFFFFFu;
            int32_t  index   = static_cast<int32_t>(cpu_.pop32());
            uint32_t listPtr = cpu_.pop32() & 0x00FFFFFFu;
            AEDescStore* s = findStore(listPtr);
            if (!s) return result(kErrAENotAEDesc);
            if (index < 1 || static_cast<size_t>(index) > s->items.size()) return result(kErrAEIllegalIndex);
            const AEDescItem& item = s->items[static_cast<size_t>(index - 1)];
            if (typePtr) mem_.write32(typePtr, item.descType);
            if (szPtr)   mem_.write32(szPtr, static_cast<uint32_t>(item.data.size()));
            return result(0);
        }
        case 0x0E: { // AEDeleteItem(list, index) -> OSErr (8B)
            int32_t  index   = static_cast<int32_t>(cpu_.pop32());
            uint32_t listPtr = cpu_.pop32() & 0x00FFFFFFu;
            AEDescStore* s = findStore(listPtr);
            if (!s) return result(kErrAENotAEDesc);
            if (index < 1 || static_cast<size_t>(index) > s->items.size()) return result(kErrAEIllegalIndex);
            uint32_t child = s->items[static_cast<size_t>(index - 1)].childHandle;
            s->items.erase(s->items.begin() + (index - 1));
            if (child) disposeAEDescRecursive(child);
            return result(0);
        }
        case 0x0F:   // AEPutParamPtr / AEPutKeyPtr(ae, keyword, typeCode, dataPtr, dataSize) -> OSErr (20B)
        case 0x16: { // AEPutAttributePtr(ae, keyword, typeCode, dataPtr, dataSize) -> OSErr (20B)
            int32_t  dataSize = static_cast<int32_t>(cpu_.pop32());
            uint32_t dataPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t typeCode = cpu_.pop32();
            uint32_t keyword  = cpu_.pop32();
            uint32_t aePtr    = cpu_.pop32() & 0x00FFFFFFu;
            AEDescItem item;
            item.keyword = keyword;
            item.descType = typeCode;
            readGuestBytes(dataPtr, dataSize, item.data);
            uint32_t h = readDescHandle(aePtr);
            if (sel == 0x16) {
                auto it = aeDescs_.find(h);
                if (it == aeDescs_.end()) return result(kErrAENotAEDesc);
                if (it->second.descType != kAevt) return result(kErrAENotAppleEvent);
                std::vector<uint8_t> v;
                if (keyword == fourCC("evcl") || keyword == fourCC("evid")) {
                    if (!coerceAEData(typeCode, item.data, fourCC("type"), v) || v.size() < 4) return result(kErrAECoercionFail);
                    uint32_t val = (uint32_t(v[0]) << 24) | (uint32_t(v[1]) << 16) | (uint32_t(v[2]) << 8) | v[3];
                    (keyword == fourCC("evcl") ? it->second.eventClass : it->second.eventID) = val;
                    return result(0);
                }
                if (keyword == fourCC("rtid") || keyword == fourCC("tran")) {
                    if (!coerceAEData(typeCode, item.data, fourCC("long"), v) || v.size() < 4) return result(kErrAECoercionFail);
                    int32_t val = static_cast<int32_t>((uint32_t(v[0]) << 24) | (uint32_t(v[1]) << 16) | (uint32_t(v[2]) << 8) | v[3]);
                    if (keyword == fourCC("rtid")) it->second.returnID = static_cast<int16_t>(val);
                    else it->second.transactionID = val;
                    return result(0);
                }
                return result(putKeyed(h, std::move(item), true));
            }
            return result(putKeyed(h, std::move(item), false));
        }
        case 0x10:   // AEPutParamDesc / AEPutKeyDesc(ae, keyword, theAEDesc) -> OSErr (12B)
        case 0x27: { // AEPutAttributeDesc(ae, keyword, theAEDesc) -> OSErr (12B)
            uint32_t descPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t keyword = cpu_.pop32();
            uint32_t aePtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t h = readDescHandle(aePtr);
            if (!aeDescs_.count(h)) return result(kErrAENotAEDesc);
            AEDescItem item;
            if (!readAEDescItem(descPtr, item)) return result(kErrAENotAEDesc);
            item.keyword = keyword;
            return result(putKeyed(h, std::move(item), sel == 0x27));
        }
        case 0x11:   // AEGetParamPtr / AEGetKeyPtr(ae, keyword, desiredType, VAR typeCode, dataPtr, maxSize, VAR actualSize) (28B)
        case 0x15: { // AEGetAttributePtr(ae, keyword, desiredType, VAR typeCode, dataPtr, maxSize, VAR actualSize) (28B)
            uint32_t actualSzPtr = cpu_.pop32() & 0x00FFFFFFu;
            int32_t  maxSize     = static_cast<int32_t>(cpu_.pop32());
            uint32_t dataPtr     = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t typeCodePtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t desiredType = cpu_.pop32();
            uint32_t keyword     = cpu_.pop32();
            uint32_t aePtr       = cpu_.pop32() & 0x00FFFFFFu;
            AEDescStore* s = findStore(aePtr);
            if (!s) return result(kErrAENotAEDesc);
            AEDescItem item;
            if (sel == 0x15) {
                if (!getAttr(*s, keyword, item)) return result(kErrAEDescNotFound);
            } else {
                int idx = findKeyIdx(s->items, keyword);
                if (idx < 0) return result(kErrAEDescNotFound);
                item = s->items[static_cast<size_t>(idx)];
            }
            uint32_t t = 0;
            std::vector<uint8_t> d;
            int16_t err = itemDataAs(item, desiredType, t, d);
            if (err) return result(err);
            writePtrResult(typeCodePtr, dataPtr, maxSize, actualSzPtr, t, d);
            return result(0);
        }
        case 0x12:   // AEGetParamDesc / AEGetKeyDesc(ae, keyword, desiredType, VAR result) -> OSErr (16B)
        case 0x26: { // AEGetAttributeDesc(ae, keyword, desiredType, VAR result) -> OSErr (16B)
            uint32_t resPtr      = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t desiredType = cpu_.pop32();
            uint32_t keyword     = cpu_.pop32();
            uint32_t aePtr       = cpu_.pop32() & 0x00FFFFFFu;
            AEDescStore* s = findStore(aePtr);
            if (!s) { writeDesc(resPtr, kNull, 0); return result(kErrAENotAEDesc); }
            AEDescItem item;
            if (sel == 0x26) {
                int idx = findKeyIdx(s->attrs, keyword);
                if (idx >= 0) item = s->attrs[static_cast<size_t>(idx)];
                else if (!getAttr(*s, keyword, item)) { writeDesc(resPtr, kNull, 0); return result(kErrAEDescNotFound); }
            } else {
                int idx = findKeyIdx(s->items, keyword);
                if (idx < 0) { writeDesc(resPtr, kNull, 0); return result(kErrAEDescNotFound); }
                item = s->items[static_cast<size_t>(idx)];
            }
            int16_t err = descFromItemAs(item, desiredType, resPtr);
            if (err) writeDesc(resPtr, kNull, 0);
            return result(err);
        }
        case 0x13: { // AEDeleteParam / AEDeleteKeyDesc(ae, keyword) -> OSErr (8B)
            uint32_t keyword = cpu_.pop32();
            uint32_t aePtr   = cpu_.pop32() & 0x00FFFFFFu;
            AEDescStore* s = findStore(aePtr);
            if (!s) return result(kErrAENotAEDesc);
            int idx = findKeyIdx(s->items, keyword);
            if (idx < 0) return result(kErrAEDescNotFound);
            uint32_t child = s->items[static_cast<size_t>(idx)].childHandle;
            s->items.erase(s->items.begin() + idx);
            if (child) disposeAEDescRecursive(child);
            return result(0);
        }
        case 0x29:   // AESizeOfParam / AESizeOfKeyDesc(ae, keyword, VAR typeCode, VAR dataSize) -> OSErr (16B)
        case 0x28: { // AESizeOfAttribute(ae, keyword, VAR typeCode, VAR dataSize) -> OSErr (16B)
            uint32_t szPtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t typePtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t keyword = cpu_.pop32();
            uint32_t aePtr   = cpu_.pop32() & 0x00FFFFFFu;
            AEDescStore* s = findStore(aePtr);
            if (!s) return result(kErrAENotAEDesc);
            AEDescItem item;
            if (sel == 0x28) {
                if (!getAttr(*s, keyword, item)) return result(kErrAEDescNotFound);
            } else {
                int idx = findKeyIdx(s->items, keyword);
                if (idx < 0) return result(kErrAEDescNotFound);
                item = s->items[static_cast<size_t>(idx)];
            }
            if (typePtr) mem_.write32(typePtr, item.descType);
            if (szPtr)   mem_.write32(szPtr, static_cast<uint32_t>(item.data.size()));
            return result(0);
        }
        case 0x14: { // AECreateAppleEvent(evClass, evID, target, returnID, transactionID, VAR result) -> OSErr (22B)
            uint32_t resPtr        = cpu_.pop32() & 0x00FFFFFFu;
            int32_t  transactionID = static_cast<int32_t>(cpu_.pop32());
            int16_t  returnID      = static_cast<int16_t>(cpu_.pop16());
            uint32_t targetPtr     = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t evID          = cpu_.pop32();
            uint32_t evClass       = cpu_.pop32();
            AEDescStore s;
            s.descType = kAevt;
            s.isRecord = true;
            s.eventClass = evClass;
            s.eventID = evID;
            if (returnID == -1) returnID = static_cast<int16_t>(1 + (aeSendCount_ + aeDispatchCount_ + aeDescs_.size()) % 0x7FFF); // kAutoGenerateReturnID
            s.returnID = returnID;
            s.transactionID = transactionID;
            AEDescItem target;
            if (targetPtr && readAEDescItem(targetPtr, target) && target.descType != kNull && !target.childHandle) {
                target.keyword = fourCC("addr");
                s.attrs.push_back(std::move(target));
            } else if (target.childHandle) {
                disposeAEDescRecursive(target.childHandle);
            }
            uint32_t h = createAEDescHandle(s);
            writeDesc(resPtr, s.descType, h);
            return result(0);
        }
        case 0x17: { // AESend(ae, VAR reply, sendMode, sendPriority, timeOutInTicks, idleProc, filterProc) -> OSErr (26B)
            cpu_.pop32();                                   // filterProc
            cpu_.pop32();                                   // idleProc
            cpu_.pop32();                                   // timeOutInTicks
            cpu_.pop16();                                   // sendPriority
            int32_t  sendMode = static_cast<int32_t>(cpu_.pop32());
            uint32_t replyPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t aePtr    = cpu_.pop32() & 0x00FFFFFFu;
            AEDescStore* s = findStore(aePtr);
            if (!s) { writeDesc(replyPtr, kNull, 0); return result(kErrAENotAEDesc); }
            if (s->descType != kAevt) { writeDesc(replyPtr, kNull, 0); return result(kErrAENotAppleEvent); }
            uint32_t evClass = s->eventClass;
            uint32_t evID = s->eventID;
            AEDescStore replyStore;
            replyStore.descType = kAevt;
            replyStore.isRecord = true;
            replyStore.eventClass = kAevt;
            replyStore.eventID = fourCC("ansr");
            replyStore.returnID = s->returnID;
            replyStore.transactionID = s->transactionID;
            int replyMode = sendMode & 3; // kAENoReply = 1, kAEQueueReply = 2, kAEWaitReply = 3
            aeSendCount_++;

            uint32_t replyH = createAEDescHandle(replyStore);
            uint32_t replyDesc = mem_.newPtr(8, true);
            writeDesc(replyDesc, kAevt, replyH);
            int16_t herr = dispatchAppleEventDesc(aePtr, replyDesc, evClass, evID);
            replyH = readDescHandle(replyDesc);
            if (replyDesc) mem_.disposePtr(replyDesc);
            if (herr != 0 && replyH && aeDescs_.count(replyH) &&
                findKeyIdx(aeDescs_[replyH].items, fourCC("errn")) < 0) {
                AEDescItem errn;
                errn.keyword = fourCC("errn");
                errn.descType = fourCC("shor");
                errn.data = be16v(static_cast<uint16_t>(herr));
                putKeyed(replyH, std::move(errn), false);
            }
            if (replyMode == 3 && replyH) {
                writeDesc(replyPtr, kAevt, replyH);
            } else {
                if (replyMode == 2 && replyH && aeDescs_.count(replyH)) {
                    // kAEQueueReply: the reply arrives later as a kHighLevelEvent 'aevt'/'ansr'
                    std::vector<AEDescItem> items;
                    for (const auto& it : aeDescs_[replyH].items) {
                        AEDescItem c = it;
                        if (c.childHandle) c.childHandle = cloneAEDescHandle(c.childHandle);
                        items.push_back(std::move(c));
                    }
                    postAppleEvent(kAevt, fourCC("ansr"));
                    if (!pendingAEEvents_.empty()) pendingAEEvents_.back().params = std::move(items);
                }
                if (replyH) disposeAEDescRecursive(replyH);
                writeDesc(replyPtr, kNull, 0);
            }
            return result(herr == kErrAEEventNotHandled ? kErrAEEventNotHandled : 0);
        }
        case 0x1B: { // AEProcessAppleEvent(theEventRecord) -> OSErr (4B)
            uint32_t evPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (!evPtr || evPtr + 16u > RAM_SIZE) return result(kErrAEEventNotHandled);
            uint16_t what = mem_.read16(evPtr + 0);
            if (what != kHighLevelEvent) return result(kErrAEEventNotHandled);
            uint32_t evClass = mem_.read32(evPtr + 2);
            MacPoint wh = mem_.readPoint(evPtr + 10);
            uint32_t evID = (static_cast<uint32_t>(static_cast<uint16_t>(wh.v)) << 16) |
                             static_cast<uint16_t>(wh.h);

            // Pop matching queued event parameters if available
            QueuedAppleEvent qev;
            qev.eventClass = evClass;
            qev.eventID = evID;
            for (auto it = pendingAEEvents_.begin(); it != pendingAEEvents_.end(); ++it) {
                if (it->eventClass == evClass && it->eventID == evID) {
                    qev = std::move(*it);
                    pendingAEEvents_.erase(it);
                    break;
                }
            }

            AEDescStore aeStore;
            aeStore.descType = kAevt;
            aeStore.isRecord = true;
            aeStore.eventClass = evClass;
            aeStore.eventID = evID;
            aeStore.items = std::move(qev.params);
            uint32_t aeH = createAEDescHandle(aeStore);

            AEDescStore replyStore;
            replyStore.descType = kAevt;
            replyStore.isRecord = true;
            replyStore.eventClass = kAevt;
            replyStore.eventID = fourCC("ansr");
            uint32_t replyH = createAEDescHandle(replyStore);

            uint32_t aeDescPtr    = mem_.newPtr(8, true);
            uint32_t replyDescPtr = mem_.newPtr(8, true);
            writeDesc(aeDescPtr, kAevt, aeH);
            writeDesc(replyDescPtr, kAevt, replyH);

            int16_t err = dispatchAppleEventDesc(aeDescPtr, replyDescPtr, evClass, evID);

            aeH = readDescHandle(aeDescPtr);
            replyH = readDescHandle(replyDescPtr);
            if (aeH) disposeAEDescRecursive(aeH);
            if (replyH) disposeAEDescRecursive(replyH);
            if (aeDescPtr) mem_.disposePtr(aeDescPtr);
            if (replyDescPtr) mem_.disposePtr(replyDescPtr);
            return result(err);
        }
        case 0x18: { // AEResumeTheCurrentEvent(ae, reply, dispatcher, handlerRefcon) -> OSErr (16B)
            uint32_t refCon     = cpu_.pop32();
            uint32_t dispatcher = cpu_.pop32();
            uint32_t replyPtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t aePtr      = cpu_.pop32() & 0x00FFFFFFu;
            AEDescStore* s = findStore(aePtr);
            if (!s) return result(kErrAENotAEDesc);
            if (dispatcher == 0xFFFFFFFFu) { // kAEUseStandardDispatch
                dispatchAppleEventDesc(aePtr, replyPtr, s->eventClass, s->eventID);
            } else if ((dispatcher & 0x00FFFFFFu) >= 0x400u && (dispatcher & 0x00FFFFFFu) < RAM_SIZE) {
                invokeAEHandlerProc(dispatcher, aePtr, replyPtr, refCon);
            }
            return result(0);
        }
        case 0x19: cpu_.pop32(); return result(0); // AEResetTimer(reply)
        case 0x1A: { // AEGetTheCurrentEvent(VAR theAppleEvent) -> OSErr (4B)
            uint32_t resPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (aeCurrentEventHandle_ && aeDescs_.count(aeCurrentEventHandle_)) {
                writeDesc(resPtr, aeCurrentEventType_, aeCurrentEventHandle_);
            } else {
                writeDesc(resPtr, kNull, 0);
            }
            return result(0);
        }
        case 0x2B: cpu_.pop32(); return result(0); // AESuspendTheCurrentEvent(ae)
        case 0x2C: { // AESetTheCurrentEvent(ae) -> OSErr (4B)
            uint32_t aePtr = cpu_.pop32() & 0x00FFFFFFu;
            if (aePtr && aePtr + 8u <= RAM_SIZE) {
                aeCurrentEventType_ = mem_.read32(aePtr);
                aeCurrentEventHandle_ = readDescHandle(aePtr);
            }
            return result(0);
        }
        case 0x1C: cpu_.pop32(); cpu_.pop32(); cpu_.pop32(); return result(0); // AEInteractWithUser
        case 0x1D: { // AEGetInteractionAllowed(VAR level) -> OSErr (4B)
            uint32_t p = cpu_.pop32() & 0x00FFFFFFu;
            if (p && p < RAM_SIZE) mem_.write8(p, aeInteractionLevel_);
            return result(0);
        }
        case 0x1E: { // AESetInteractionAllowed(level) -> OSErr (2B)
            aeInteractionLevel_ = static_cast<uint8_t>(cpu_.pop16() >> 8);
            return result(0);
        }
        case 0x1F: { // AEInstallEventHandler(evClass, evID, handler, refCon, isSys) -> OSErr (18B)
            bool isSys       = (cpu_.pop16() & 0xFF00u) != 0;
            uint32_t refCon  = cpu_.pop32();
            uint32_t proc    = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t evID    = cpu_.pop32();
            uint32_t evClass = cpu_.pop32();
            bool updated = false;
            for (auto& h : aeHandlers_) {
                if (h.eventClass == evClass && h.eventID == evID && h.isSysHandler == isSys) {
                    h.procAddr = proc;
                    h.refCon = refCon;
                    updated = true;
                    break;
                }
            }
            if (!updated) {
                aeHandlers_.push_back({evClass, evID, proc, refCon, isSys});
            }
            // Auto-queue 'aevt'/'oapp' on launch when an app installs its oapp (or wildcard) handler!
            uint32_t kOapp = fourCC("oapp");
            if (!oappAutoQueued_ &&
                (evClass == kAevt || evClass == kWild) &&
                (evID == kOapp || evID == kWild)) {
                oappAutoQueued_ = true;
                postAppleEvent(kAevt, kOapp);
            }
            return result(0);
        }
        case 0x20: { // AERemoveEventHandler(evClass, evID, handler, isSys) -> OSErr (14B)
            bool isSys       = (cpu_.pop16() & 0xFF00u) != 0;
            uint32_t proc    = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t evID    = cpu_.pop32();
            uint32_t evClass = cpu_.pop32();
            for (auto it = aeHandlers_.begin(); it != aeHandlers_.end(); ++it) {
                if (it->eventClass == evClass && it->eventID == evID &&
                    it->isSysHandler == isSys && (proc == 0 || it->procAddr == proc)) {
                    aeHandlers_.erase(it);
                    return result(0);
                }
            }
            return result(kErrAEHandlerNotFound);
        }
        case 0x21: { // AEGetEventHandler(evClass, evID, VAR handler, VAR refCon, isSys) -> OSErr (18B)
            bool isSys          = (cpu_.pop16() & 0xFF00u) != 0;
            uint32_t refConPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t handlerPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t evID       = cpu_.pop32();
            uint32_t evClass    = cpu_.pop32();
            for (const auto& h : aeHandlers_) {
                if (h.eventClass == evClass && h.eventID == evID && h.isSysHandler == isSys) {
                    if (handlerPtr) mem_.write32(handlerPtr, h.procAddr);
                    if (refConPtr)  mem_.write32(refConPtr, h.refCon);
                    return result(0);
                }
            }
            return result(kErrAEHandlerNotFound);
        }
        case 0x22: { // AEInstallCoercionHandler(fromType, toType, handler, refCon, fromTypeIsDesc, isSys) -> OSErr (20B)
            bool isSys       = (cpu_.pop16() & 0xFF00u) != 0;
            bool fromIsDesc  = (cpu_.pop16() & 0xFF00u) != 0;
            uint32_t refCon  = cpu_.pop32();
            uint32_t proc    = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t toType  = cpu_.pop32();
            uint32_t fromType = cpu_.pop32();
            for (auto& e : aeCoercionHandlers_) {
                if (e.fromType == fromType && e.toType == toType && e.isSys == isSys) {
                    e.proc = proc; e.refCon = refCon; e.fromIsDesc = fromIsDesc;
                    return result(0);
                }
            }
            aeCoercionHandlers_.push_back({fromType, toType, proc, refCon, fromIsDesc, isSys});
            return result(0);
        }
        case 0x23: { // AERemoveCoercionHandler(fromType, toType, handler, isSys) -> OSErr (14B)
            bool isSys        = (cpu_.pop16() & 0xFF00u) != 0;
            uint32_t proc     = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t toType   = cpu_.pop32();
            uint32_t fromType = cpu_.pop32();
            for (auto it = aeCoercionHandlers_.begin(); it != aeCoercionHandlers_.end(); ++it) {
                if (it->fromType == fromType && it->toType == toType && it->isSys == isSys &&
                    (proc == 0 || it->proc == proc)) {
                    aeCoercionHandlers_.erase(it);
                    return result(0);
                }
            }
            return result(kErrAEHandlerNotFound);
        }
        case 0x24: { // AEGetCoercionHandler(fromType, toType, VAR handler, VAR refCon, VAR fromTypeIsDesc, isSys) (22B)
            bool isSys         = (cpu_.pop16() & 0xFF00u) != 0;
            uint32_t isDescPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t refConPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t procPtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t toType    = cpu_.pop32();
            uint32_t fromType  = cpu_.pop32();
            for (const auto& e : aeCoercionHandlers_) {
                if (e.fromType == fromType && e.toType == toType && e.isSys == isSys) {
                    if (procPtr)   mem_.write32(procPtr, e.proc);
                    if (refConPtr) mem_.write32(refConPtr, e.refCon);
                    if (isDescPtr) mem_.write8(isDescPtr, e.fromIsDesc ? 1 : 0);
                    return result(0);
                }
            }
            return result(kErrAEHandlerNotFound);
        }
        case 0x25: { // AECreateDesc(typeCode, dataPtr, dataSize, VAR result) -> OSErr (16B)
            uint32_t resPtr   = cpu_.pop32() & 0x00FFFFFFu;
            int32_t  dataSize = static_cast<int32_t>(cpu_.pop32());
            uint32_t dataPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t typeCode = cpu_.pop32();
            AEDescStore s;
            s.descType = typeCode;
            readGuestBytes(dataPtr, dataSize, s.rawData);
            uint32_t h = createAEDescHandle(s);
            writeDesc(resPtr, typeCode, h);
            return result(0);
        }
        case 0x41: { // AEManagerInfo(keyWord, VAR result) -> OSErr (8B)
            uint32_t resPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t keyWord = cpu_.pop32();
            uint32_t val = 0;
            if (keyWord == fourCC("pend")) val = static_cast<uint32_t>(pendingAEEvents_.size());
            else if (keyWord == fourCC("hndl")) val = static_cast<uint32_t>(aeHandlers_.size());
            if (resPtr) mem_.write32(resPtr, val);
            return result(0);
        }
        default: {
            if (paramBytes > 0) cpu_.a[7] += paramBytes;
            return result(kErrAEEventNotHandled);
        }
    }
}

bool Toolbox::handleAliasDispatch() {
    uint16_t sel = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
    if (sel == 0x0000u) {
        // FindFolder(vRefNum:2, folderType:4, createFolder:2, VAR foundVRefNum:4, VAR foundDirID:4) -> OSErr(2)
        uint32_t foundDirPtr  = cpu_.pop32();
        uint32_t foundVRefPtr = cpu_.pop32();
        uint16_t createFlag   = cpu_.pop16();
        uint32_t folderType   = cpu_.pop32();
        int16_t  vRefNum      = static_cast<int16_t>(cpu_.pop16());
        int16_t  outVRef      = MacVFS::DEFAULT_VREFNUM;
        int32_t  outDirID     = MacVFS::SYS_DIR_ID;
        bool create = ((createFlag & 0xFF00u) != 0) || ((createFlag & 0x00FFu) != 0);
        int16_t err = vfs_.findFolder(vRefNum, folderType, create, outVRef, outDirID);
        if (err == MacVFS::noErr) {
            if (foundVRefPtr) mem_.write16(foundVRefPtr, static_cast<uint16_t>(outVRef));
            if (foundDirPtr)  mem_.write32(foundDirPtr, static_cast<uint32_t>(outDirID));
        }
        mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
        return true;
    }

    constexpr uint32_t kAliasMagic = 0x414C4953u; // 'ALIS'
    struct ParsedAlias {
        uint32_t userType = 0;
        int16_t vRefNum = MacVFS::DEFAULT_VREFNUM;
        int32_t nodeId = 0;
        int32_t parID = 0;
        bool isDir = false;
        std::string leaf;
        std::string fullPath;
        std::string volName;
    };

    auto readFSSpec = [&](uint32_t sp, int16_t& vRef, int32_t& parID, std::string& name) {
        vRef = sp ? static_cast<int16_t>(mem_.read16(sp + 0)) : MacVFS::DEFAULT_VREFNUM;
        parID = sp ? static_cast<int32_t>(mem_.read32(sp + 2)) : MacVFS::ROOT_DIR_ID;
        name = sp ? mem_.readPString(sp + 6) : "";
    };
    auto writeFSSpec = [&](uint32_t sp, int16_t vRef, int32_t parID, const std::string& name) {
        if (!sp) return;
        mem_.write16(sp + 0, static_cast<uint16_t>(vRef));
        mem_.write32(sp + 2, static_cast<uint32_t>(parID));
        mem_.writePString(sp + 6, name, 63);
    };
    auto buildFullPath = [&](int32_t nodeId) -> std::string {
        std::vector<std::string> comps;
        int32_t cur = nodeId;
        for (int guard = 0; guard < 64 && cur > 0; ++guard) {
            const auto* n = vfs_.findNodeById(cur);
            if (!n) break;
            if (n->id == MacVFS::ROOT_DIR_ID) {
                comps.push_back(vfs_.volumeName());
                break;
            }
            comps.push_back(n->name);
            cur = n->parentId;
        }
        if (comps.empty()) return vfs_.volumeName();
        if (comps.back() != vfs_.volumeName()) comps.push_back(vfs_.volumeName());
        std::string out;
        for (auto it = comps.rbegin(); it != comps.rend(); ++it) {
            if (!out.empty()) out.push_back(':');
            out += *it;
        }
        return out;
    };
    auto serializeAlias = [&](const ParsedAlias& a) -> std::vector<uint8_t> {
        std::vector<uint8_t> buf;
        auto put16 = [&](uint16_t v) {
            buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
            buf.push_back(static_cast<uint8_t>(v & 0xFFu));
        };
        auto put32 = [&](uint32_t v) {
            buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
            buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
            buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
            buf.push_back(static_cast<uint8_t>(v & 0xFFu));
        };
        auto putStr = [&](const std::string& s) {
            uint16_t n = static_cast<uint16_t>(std::min<size_t>(s.size(), 1024));
            put16(n);
            buf.insert(buf.end(), s.begin(), s.begin() + n);
        };
        put32(a.userType);
        put16(0); // aliasSize patched below
        put32(kAliasMagic);
        put16(2); // AliasRecord version 2
        put16(static_cast<uint16_t>(a.vRefNum));
        put32(static_cast<uint32_t>(a.nodeId));
        put32(static_cast<uint32_t>(a.parID));
        put16(a.isDir ? 1u : 0u);
        putStr(a.leaf);
        putStr(a.fullPath);
        putStr(a.volName);
        uint16_t total = static_cast<uint16_t>(std::min<size_t>(buf.size(), 65535));
        buf[4] = static_cast<uint8_t>((total >> 8) & 0xFFu);
        buf[5] = static_cast<uint8_t>(total & 0xFFu);
        return buf;
    };
    auto parseAliasHandle = [&](uint32_t h, ParsedAlias& out) -> bool {
        h &= 0x00FFFFFFu;
        if (!h) return false;
        uint32_t sz = mem_.getHandleSize(h);
        uint32_t p = mem_.derefHandle(h);
        if (!p || sz < 24u) return false;
        std::vector<uint8_t> buf(sz);
        mem_.readBytes(p, buf.data(), sz);
        auto get16 = [&](size_t& off, uint16_t& v) -> bool {
            if (off + 2 > buf.size()) return false;
            v = static_cast<uint16_t>((static_cast<uint16_t>(buf[off]) << 8) | buf[off + 1]);
            off += 2;
            return true;
        };
        auto get32 = [&](size_t& off, uint32_t& v) -> bool {
            if (off + 4 > buf.size()) return false;
            v = (static_cast<uint32_t>(buf[off]) << 24) |
                (static_cast<uint32_t>(buf[off + 1]) << 16) |
                (static_cast<uint32_t>(buf[off + 2]) << 8) |
                static_cast<uint32_t>(buf[off + 3]);
            off += 4;
            return true;
        };
        auto getStr = [&](size_t& off, std::string& s) -> bool {
            uint16_t n = 0;
            if (!get16(off, n) || off + n > buf.size()) return false;
            s.assign(reinterpret_cast<const char*>(buf.data() + off), n);
            off += n;
            return true;
        };
        size_t off = 0;
        uint16_t aliasSz = 0, ver = 0, vRefRaw = 0, isDirRaw = 0;
        uint32_t magic = 0, nodeRaw = 0, parRaw = 0;
        if (!get32(off, out.userType) || !get16(off, aliasSz) || !get32(off, magic) || magic != kAliasMagic) {
            return false;
        }
        if (!get16(off, ver) || !get16(off, vRefRaw) || !get32(off, nodeRaw) ||
            !get32(off, parRaw) || !get16(off, isDirRaw)) {
            return false;
        }
        out.vRefNum = static_cast<int16_t>(vRefRaw);
        out.nodeId = static_cast<int32_t>(nodeRaw);
        out.parID = static_cast<int32_t>(parRaw);
        out.isDir = (isDirRaw != 0);
        return getStr(off, out.leaf) && getStr(off, out.fullPath) && getStr(off, out.volName);
    };
    auto writeAliasHandle = [&](uint32_t h, const ParsedAlias& a) -> bool {
        auto bytes = serializeAlias(a);
        if (!mem_.setHandleSize(h, static_cast<uint32_t>(bytes.size()))) return false;
        uint32_t p = mem_.derefHandle(h);
        if (!p) return false;
        mem_.writeBytes(p, bytes.data(), static_cast<uint32_t>(bytes.size()));
        return true;
    };
    auto createAliasHandle = [&](const ParsedAlias& a) -> uint32_t {
        auto bytes = serializeAlias(a);
        uint32_t h = mem_.newHandle(static_cast<uint32_t>(bytes.size()));
        if (!h) return 0;
        uint32_t p = mem_.derefHandle(h);
        if (p) mem_.writeBytes(p, bytes.data(), static_cast<uint32_t>(bytes.size()));
        return h;
    };

    uint8_t lowSel = static_cast<uint8_t>(sel & 0xFFu);
    switch (lowSel) {
        case 0x02: { // NewAlias(fromFile:4, target:4, VAR alias:4) -> OSErr(2)
            uint32_t aliasOutPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t targetPtr   = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop32(); // fromFile (optional relative base)
            int16_t vRef = 0; int32_t parID = 0; std::string name;
            readFSSpec(targetPtr, vRef, parID, name);
            int16_t rerr = MacVFS::noErr;
            const auto* node = vfs_.resolveNode(vRef, parID, name, &rerr);
            if (!node) {
                if (aliasOutPtr) mem_.write32(aliasOutPtr, 0);
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(rerr != MacVFS::noErr ? rerr : MacVFS::fnfErr));
                return true;
            }
            ParsedAlias rec;
            rec.vRefNum = MacVFS::DEFAULT_VREFNUM;
            rec.nodeId = node->id;
            rec.parID = node->parentId;
            rec.isDir = node->isDir;
            rec.leaf = node->name;
            rec.fullPath = buildFullPath(node->id);
            rec.volName = vfs_.volumeName();
            uint32_t h = createAliasHandle(rec);
            if (aliasOutPtr) mem_.write32(aliasOutPtr, h);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(h ? MacVFS::noErr : -108));
            return true;
        }
        case 0x08: { // NewAliasMinimal(target:4, VAR alias:4) -> OSErr(2)
            uint32_t aliasOutPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t targetPtr   = cpu_.pop32() & 0x00FFFFFFu;
            int16_t vRef = 0; int32_t parID = 0; std::string name;
            readFSSpec(targetPtr, vRef, parID, name);
            int16_t rerr = MacVFS::noErr;
            const auto* node = vfs_.resolveNode(vRef, parID, name, &rerr);
            if (!node) {
                if (aliasOutPtr) mem_.write32(aliasOutPtr, 0);
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(rerr != MacVFS::noErr ? rerr : MacVFS::fnfErr));
                return true;
            }
            ParsedAlias rec;
            rec.vRefNum = MacVFS::DEFAULT_VREFNUM;
            rec.nodeId = 0; // minimal alias resolves by path/parent+name
            rec.parID = node->parentId;
            rec.isDir = node->isDir;
            rec.leaf = node->name;
            rec.fullPath = buildFullPath(node->id);
            rec.volName = vfs_.volumeName();
            uint32_t h = createAliasHandle(rec);
            if (aliasOutPtr) mem_.write32(aliasOutPtr, h);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(h ? MacVFS::noErr : -108));
            return true;
        }
        case 0x09: { // NewAliasMinimalFromFullPath(fullPathLength:2, fullPath:4, zoneName:4, serverName:4, VAR alias:4) -> OSErr(2)
            uint32_t aliasOutPtr = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop32(); // serverName
            cpu_.pop32(); // zoneName
            uint32_t fullPathPtr = cpu_.pop32() & 0x00FFFFFFu;
            int16_t  pathLen     = static_cast<int16_t>(cpu_.pop16());
            std::string fullPath;
            if (fullPathPtr && pathLen > 0) {
                uint32_t clamped = std::min<uint32_t>(static_cast<uint32_t>(pathLen), 1024u);
                if (fullPathPtr + clamped <= RAM_SIZE) {
                    fullPath.resize(clamped);
                    mem_.readBytes(fullPathPtr, fullPath.data(), clamped);
                }
            }
            std::string trimmed = fullPath;
            while (!trimmed.empty() && trimmed.back() == ':') trimmed.pop_back();
            std::string volName = vfs_.volumeName();
            std::string leaf = trimmed;
            size_t firstColon = trimmed.find(':');
            if (firstColon != std::string::npos) {
                if (firstColon > 0) volName = trimmed.substr(0, firstColon);
                size_t lastColon = trimmed.rfind(':');
                leaf = trimmed.substr(lastColon + 1);
            }
            ParsedAlias rec;
            rec.vRefNum = MacVFS::DEFAULT_VREFNUM;
            rec.nodeId = 0;
            rec.parID = 0;
            rec.isDir = (!fullPath.empty() && fullPath.back() == ':');
            rec.leaf = leaf;
            rec.fullPath = trimmed;
            rec.volName = volName;
            uint32_t h = createAliasHandle(rec);
            if (aliasOutPtr) mem_.write32(aliasOutPtr, h);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(h ? MacVFS::noErr : -108));
            return true;
        }
        case 0x03: { // ResolveAlias(fromFile:4, alias:4, VAR target:4, VAR wasChanged:4) -> OSErr(2)
            uint32_t wasChangedPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t targetPtr     = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t aliasH        = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop32(); // fromFile
            if (wasChangedPtr) mem_.write8(wasChangedPtr, 0);
            ParsedAlias rec;
            if (!parseAliasHandle(aliasH, rec)) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(MacVFS::paramErr));
                return true;
            }
            const MacVFS::VfsNode* node = nullptr;
            if (rec.parID > 0 && !rec.leaf.empty()) {
                node = vfs_.resolveNode(rec.vRefNum, rec.parID, rec.leaf);
            }
            if (!node && !rec.fullPath.empty()) {
                node = vfs_.resolveNode(MacVFS::DEFAULT_VREFNUM, MacVFS::ROOT_DIR_ID, rec.fullPath);
            }
            if (!node && rec.nodeId > 0) {
                node = vfs_.findNodeById(rec.nodeId);
            }
            if (!node) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(MacVFS::fnfErr));
                return true;
            }
            writeFSSpec(targetPtr, MacVFS::DEFAULT_VREFNUM, node->parentId, node->name);
            std::string curPath = buildFullPath(node->id);
            bool changed = (rec.parID != node->parentId) ||
                           (rec.leaf != node->name) ||
                           (rec.fullPath != curPath) ||
                           (rec.isDir != node->isDir) ||
                           (rec.nodeId != 0 && rec.nodeId != node->id);
            if (changed) {
                rec.parID = node->parentId;
                rec.leaf = node->name;
                rec.fullPath = curPath;
                rec.isDir = node->isDir;
                if (rec.nodeId != 0) rec.nodeId = node->id;
                rec.volName = vfs_.volumeName();
                writeAliasHandle(aliasH, rec);
                if (wasChangedPtr) mem_.write8(wasChangedPtr, 1);
            }
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(MacVFS::noErr));
            return true;
        }
        case 0x06: { // UpdateAlias(fromFile:4, target:4, alias:4, VAR wasChanged:4) -> OSErr(2)
            uint32_t wasChangedPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t aliasH        = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t targetPtr     = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop32(); // fromFile
            if (wasChangedPtr) mem_.write8(wasChangedPtr, 0);
            ParsedAlias rec;
            if (!parseAliasHandle(aliasH, rec)) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(MacVFS::paramErr));
                return true;
            }
            int16_t vRef = 0; int32_t parID = 0; std::string name;
            readFSSpec(targetPtr, vRef, parID, name);
            int16_t rerr = MacVFS::noErr;
            const auto* node = vfs_.resolveNode(vRef, parID, name, &rerr);
            if (!node) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(rerr != MacVFS::noErr ? rerr : MacVFS::fnfErr));
                return true;
            }
            std::string newPath = buildFullPath(node->id);
            bool changed = (rec.nodeId != node->id) ||
                           (rec.parID != node->parentId) ||
                           (rec.leaf != node->name) ||
                           (rec.fullPath != newPath) ||
                           (rec.isDir != node->isDir);
            if (changed) {
                rec.vRefNum = MacVFS::DEFAULT_VREFNUM;
                rec.nodeId = node->id;
                rec.parID = node->parentId;
                rec.isDir = node->isDir;
                rec.leaf = node->name;
                rec.fullPath = newPath;
                rec.volName = vfs_.volumeName();
                writeAliasHandle(aliasH, rec);
                if (wasChangedPtr) mem_.write8(wasChangedPtr, 1);
            }
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(MacVFS::noErr));
            return true;
        }
        case 0x07: { // GetAliasInfo(alias:4, index:2, VAR theString:4) -> OSErr(2)
            uint32_t strPtr = cpu_.pop32() & 0x00FFFFFFu;
            int16_t  index  = static_cast<int16_t>(cpu_.pop16());
            uint32_t aliasH = cpu_.pop32() & 0x00FFFFFFu;
            ParsedAlias rec;
            if (!parseAliasHandle(aliasH, rec)) {
                if (strPtr) mem_.writePString(strPtr, "", 63);
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(MacVFS::paramErr));
                return true;
            }
            std::string info;
            if (index == -3 || index == -2) {
                info.clear(); // asiZoneName / asiServerName (local HFS volume)
            } else if (index == -1) {
                info = rec.volName; // asiVolumeName
            } else if (index == 0) {
                info = rec.leaf; // asiAliasName
            } else {
                // Split fullPath into components; drop leaf, walk ancestors backwards (1 = parent, ...)
                std::vector<std::string> parts;
                size_t start = 0;
                while (start <= rec.fullPath.size()) {
                    size_t c = rec.fullPath.find(':', start);
                    std::string tok = (c == std::string::npos) ? rec.fullPath.substr(start)
                                                               : rec.fullPath.substr(start, c - start);
                    if (!tok.empty()) parts.push_back(tok);
                    if (c == std::string::npos) break;
                    start = c + 1;
                }
                if (parts.size() >= 2) {
                    parts.pop_back(); // remove leaf
                    size_t idx = static_cast<size_t>(index);
                    if (idx <= parts.size()) {
                        info = parts[parts.size() - idx];
                    }
                }
            }
            if (strPtr) mem_.writePString(strPtr, info, 63);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(MacVFS::noErr));
            return true;
        }
        case 0x0C: { // ResolveAliasFile(VAR theSpec:4, resolveAliasChains:2, VAR targetIsFolder:4, VAR wasAliased:4) -> OSErr(2)
            uint32_t wasAliasedPtr     = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t targetIsFolderPtr = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop16(); // resolveAliasChains
            uint32_t specPtr           = cpu_.pop32() & 0x00FFFFFFu;
            int16_t vRef = 0; int32_t parID = 0; std::string name;
            readFSSpec(specPtr, vRef, parID, name);
            int16_t rerr = MacVFS::noErr;
            const auto* node = vfs_.resolveNode(vRef, parID, name, &rerr);
            if (!node) {
                if (targetIsFolderPtr) mem_.write8(targetIsFolderPtr, 0);
                if (wasAliasedPtr) mem_.write8(wasAliasedPtr, 0);
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(rerr != MacVFS::noErr ? rerr : MacVFS::fnfErr));
                return true;
            }
            if (targetIsFolderPtr) mem_.write8(targetIsFolderPtr, node->isDir ? 1 : 0);
            if (wasAliasedPtr) mem_.write8(wasAliasedPtr, 0);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(MacVFS::noErr));
            return true;
        }
        default: {
            uint32_t paramBytes = ((sel >> 8) & 0xFFu) * 2u;
            if (paramBytes > 0) cpu_.a[7] += paramBytes;
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(MacVFS::fnfErr));
            return true;
        }
    }
}

bool Toolbox::handleDisplayDispatch() {
    // Classic Mac OS 7.5.5 Display Manager (_DisplayDispatch / 0xABEB):
    // D0.W low byte = routine selector; high byte = parameter word count (when > 0).
    uint16_t d0 = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
    uint8_t sel = static_cast<uint8_t>(d0 & 0xFFu);
    uint32_t paramBytes = ((d0 >> 8) & 0xFFu) * 2u;

    constexpr uint32_t kMainDisplayID = 1u;
    constexpr int16_t  kDMDisplayNotFoundErr = -6220;

    auto ensureMainGD = [&]() -> uint32_t {
        uint32_t gd = colorQD_.mainGDevice();
        if (!gd) {
            colorQD_.initMainDevice(static_cast<int>(mem_.screenWidth()),
                                    static_cast<int>(mem_.screenHeight()),
                                    qd_.colorMode() ? 8 : 1);
            gd = colorQD_.mainGDevice();
            mainGDeviceHandle_ = gd;
            mainPixMapHandle_ = colorQD_.mainPixMap();
        }
        return gd;
    };

    switch (sel) {
        case 0x00: { // DMGetFirstScreenDevice(activeOnly: Boolean(2)) -> GDHandle(4)
            cpu_.pop16(); // activeOnly
            mem_.write32(cpu_.a[7], ensureMainGD());
            return true;
        }
        case 0x01: { // DMGetNextScreenDevice(theDevice:4, activeOnly:2) -> GDHandle(4)
            cpu_.pop16(); // activeOnly
            cpu_.pop32(); // theDevice
            mem_.write32(cpu_.a[7], 0u); // Single main display
            return true;
        }
        case 0x02: // DMDrawDesktopRect(globalRect:4) -> void
        case 0x03: { // DMDrawDesktopRegion(globalRgn:4) -> void
            cpu_.pop32();
            redrawDesktopAndWindows();
            return true;
        }
        case 0x06: { // DMBeginConfigureDisplays(VAR displayState:4) -> OSErr(2)
            uint32_t statePtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t h = mem_.newHandle(16, true);
            if (statePtr) mem_.write32(statePtr, h);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(h ? 0 : -108));
            return true;
        }
        case 0x07: { // DMEndConfigureDisplays(displayState:4) -> OSErr(2)
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            if (h) mem_.disposeHandle(h);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x11: { // DMSetDisplayMode(theDevice:4, mode:4, VAR depthMode:4, reserved:4, displayState:4) -> OSErr(2)
            cpu_.pop32(); // displayState
            cpu_.pop32(); // reserved
            uint32_t depthModePtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t mode = cpu_.pop32();
            uint32_t gd   = cpu_.pop32() & 0x00FFFFFFu;
            int16_t err = 0;
            uint32_t dm = depthModePtr ? mem_.read32(depthModePtr) : mode;
            int16_t bpp = 8;
            if (dm == 0x80u || dm == 1u) bpp = 1;
            else if (dm == 0x81u || dm == 2u) bpp = 2;
            else if (dm == 0x82u || dm == 4u) bpp = 4;
            else if (dm == 0x83u || dm == 8u) bpp = 8;
            if (gd) err = colorQD_.setDepth(gd, bpp, 0, 0);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
            return true;
        }
        case 0x12: { // DMCheckDisplayMode(theDevice:4, mode:4, depthMode:4, VAR switchFlags:4, reserved:4, VAR modeOk:4) -> OSErr(2)
            uint32_t modeOkPtr   = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop32(); // reserved
            uint32_t flagsPtr    = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop32(); // depthMode
            cpu_.pop32(); // mode
            cpu_.pop32(); // theDevice
            if (flagsPtr) mem_.write32(flagsPtr, 0u);
            if (modeOkPtr) mem_.write8(modeOkPtr, 1u);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x13: { // DMGetDeskRegion(VAR desktopRegion:4) -> OSErr(2)
            uint32_t rgnPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t rgn = createRectRegion({20, 0,
                                             static_cast<int16_t>(mem_.screenHeight()),
                                             static_cast<int16_t>(mem_.screenWidth())});
            if (rgnPtr) mem_.write32(rgnPtr, rgn);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x14: // DMRegisterNotifyProc(proc:4, whichPSN:4) -> OSErr(2)
        case 0x15: { // DMRemoveNotifyProc(proc:4, whichPSN:4) -> OSErr(2)
            cpu_.pop32();
            cpu_.pop32();
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x16: // DMQDIsMirroringCapable(VAR bool:4) -> OSErr(2)
        case 0x17: // DMCanMirrorNow(VAR bool:4) -> OSErr(2)
        case 0x18: { // DMIsMirroringOn(VAR bool:4) -> OSErr(2)
            uint32_t bPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (bPtr) mem_.write8(bPtr, 0u);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x1F: { // DMGetDisplayIDByGDevice(displayDevice:4, VAR displayID:4, failToMain:2) -> OSErr(2)
            uint16_t failToMain = cpu_.pop16();
            uint32_t idPtr      = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t gd         = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t mainGD     = ensureMainGD();
            if (gd == mainGD || gd == 0 || failToMain != 0) {
                if (idPtr) mem_.write32(idPtr, kMainDisplayID);
                mem_.write16(cpu_.a[7], 0);
            } else {
                if (idPtr) mem_.write32(idPtr, 0u);
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(kDMDisplayNotFoundErr));
            }
            return true;
        }
        case 0x20: { // DMGetGDeviceByDisplayID(displayID:4, VAR displayDevice:4, failToMain:2) -> OSErr(2)
            uint16_t failToMain = cpu_.pop16();
            uint32_t gdPtr      = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t dispID     = cpu_.pop32();
            uint32_t mainGD     = ensureMainGD();
            if (dispID == kMainDisplayID || dispID == 0 || failToMain != 0) {
                if (gdPtr) mem_.write32(gdPtr, mainGD);
                mem_.write16(cpu_.a[7], 0);
            } else {
                if (gdPtr) mem_.write32(gdPtr, 0u);
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(kDMDisplayNotFoundErr));
            }
            return true;
        }
        case 0x3E: { // DMGetDisplayMode(theDevice:4, switchInfo:4) -> OSErr(2)
            uint32_t swPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t gd    = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t mainGD = ensureMainGD();
            if (!gd) gd = mainGD;
            uint16_t csMode = qd_.colorMode() ? 0x0083u : 0x0080u;
            if (uint32_t gdp = mem_.derefHandle(gd)) {
                uint32_t pmH = mem_.read32(gdp + 22) & 0x00FFFFFFu;
                if (uint32_t pmp = pmH ? mem_.derefHandle(pmH) : 0) {
                    int16_t pixSize = static_cast<int16_t>(mem_.read16(pmp + 32));
                    if (pixSize == 1) csMode = 0x0080u;
                    else if (pixSize == 2) csMode = 0x0081u;
                    else if (pixSize == 4) csMode = 0x0082u;
                    else if (pixSize == 8) csMode = 0x0083u;
                    else if (pixSize == 16) csMode = 0x0084u;
                    else if (pixSize == 32) csMode = 0x0085u;
                }
            }
            if (swPtr && swPtr + 16u <= RAM_SIZE) {
                uint32_t csData = (mem_.screenWidth() << 16) | (mem_.screenHeight() & 0xFFFFu);
                uint32_t baseAddr = mem_.indexedColorMode() ? COLOR_VRAM_BASE : mem_.screenBase();
                mem_.write16(swPtr + 0, csMode);
                mem_.write32(swPtr + 2, csData);
                mem_.write16(swPtr + 6, 0u);
                mem_.write32(swPtr + 8, baseAddr);
                mem_.write32(swPtr + 12, 0u);
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        default: {
            if (paramBytes > 0) cpu_.a[7] += paramBytes;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
    }
}

bool Toolbox::handleDragDispatch() {
    // Classic Mac OS 7.5.5 Drag Manager (_DragDispatch / 0xABED):
    // D0.W = routine selector (Drag.h TWOWORDINLINE(0x70xx, 0xABED)).
    uint8_t sel = static_cast<uint8_t>(cpu_.d[0] & 0xFFu);
    constexpr int16_t kBadDragRefErr       = -1850;
    constexpr int16_t kBadDragItemErr      = -1851;
    constexpr int16_t kBadDragFlavorErr    = -1852;
    constexpr int16_t kDuplicateFlavorErr  = -1853;

    auto findSession = [&](uint32_t dragRef) -> DragSessionRecord* {
        auto it = dragSessions_.find(dragRef);
        return (it != dragSessions_.end()) ? &it->second : nullptr;
    };
    auto findItem = [&](DragSessionRecord& sess, uint32_t itemRef) -> DragItemRecord* {
        for (auto& it : sess.items) {
            if (it.itemRef == itemRef) return &it;
        }
        return nullptr;
    };
    auto findFlavor = [&](DragItemRecord& item, uint32_t flavorType) -> DragFlavorData* {
        for (auto& fl : item.flavors) {
            if (fl.flavorType == flavorType) return &fl;
        }
        return nullptr;
    };

    switch (sel) {
        case 0x01: // InstallTrackingHandler(handler:4, win:4, refCon:4) -> OSErr(2)
        case 0x02: { // InstallReceiveHandler(handler:4, win:4, refCon:4) -> OSErr(2)
            cpu_.a[7] += 12;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x03: // RemoveTrackingHandler(handler:4, win:4) -> OSErr(2)
        case 0x04: { // RemoveReceiveHandler(handler:4, win:4) -> OSErr(2)
            cpu_.a[7] += 8;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x05: { // NewDrag(VAR theDrag:4) -> OSErr(2)
            uint32_t outPtr = cpu_.pop32() & 0x00FFFFFFu;
            DragSessionRecord rec;
            rec.id = nextDragRef_++;
            rec.mousePt = mousePos_;
            uint32_t id = rec.id;
            dragSessions_[id] = std::move(rec);
            if (outPtr) mem_.write32(outPtr, id);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x06: { // DisposeDrag(theDrag:4) -> OSErr(2)
            uint32_t dragRef = cpu_.pop32();
            auto it = dragSessions_.find(dragRef);
            if (it == dragSessions_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr));
                return true;
            }
            dragSessions_.erase(it);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x07: { // AddDragItemFlavor(theDrag:4, theItemRef:4, theType:4, dataPtr:4, dataSize:4, theFlags:4) -> OSErr(2)
            uint32_t flags      = cpu_.pop32();
            uint32_t dataSize   = cpu_.pop32();
            uint32_t dataPtr    = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t flavorType = cpu_.pop32();
            uint32_t itemRef    = cpu_.pop32();
            uint32_t dragRef    = cpu_.pop32();
            auto* sess = findSession(dragRef);
            if (!sess) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr));
                return true;
            }
            auto* item = findItem(*sess, itemRef);
            if (!item) {
                DragItemRecord nr;
                nr.itemRef = itemRef;
                sess->items.push_back(std::move(nr));
                item = &sess->items.back();
            }
            if (findFlavor(*item, flavorType) != nullptr) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(kDuplicateFlavorErr));
                return true;
            }
            DragFlavorData fl;
            fl.flavorType = flavorType;
            fl.flags = flags;
            if (dataPtr && dataSize > 0 && dataPtr < RAM_SIZE) {
                uint32_t clamped = std::min<uint32_t>(dataSize, std::min<uint32_t>(RAM_SIZE - dataPtr, 1024u * 1024u));
                fl.data.resize(clamped);
                mem_.readBytes(dataPtr, fl.data.data(), clamped);
            }
            item->flavors.push_back(std::move(fl));
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x09: { // SetDragItemFlavorData(theDrag:4, itemRef:4, type:4, dataPtr:4, dataSize:4, offset:4) -> OSErr(2)
            uint32_t offset     = cpu_.pop32();
            uint32_t dataSize   = cpu_.pop32();
            uint32_t dataPtr    = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t flavorType = cpu_.pop32();
            uint32_t itemRef    = cpu_.pop32();
            uint32_t dragRef    = cpu_.pop32();
            auto* sess = findSession(dragRef);
            if (!sess) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr)); return true; }
            auto* item = findItem(*sess, itemRef);
            if (!item) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragItemErr)); return true; }
            auto* fl = findFlavor(*item, flavorType);
            if (!fl) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragFlavorErr)); return true; }
            if (dataPtr && dataSize > 0 && dataPtr < RAM_SIZE) {
                uint32_t clamped = std::min<uint32_t>(dataSize, std::min<uint32_t>(RAM_SIZE - dataPtr, 1024u * 1024u));
                if (static_cast<size_t>(offset) + clamped > fl->data.size()) {
                    fl->data.resize(static_cast<size_t>(offset) + clamped, 0);
                }
                mem_.readBytes(dataPtr, fl->data.data() + offset, clamped);
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0A: // SetDragSendProc
        case 0x0B: // SetDragInputProc
        case 0x0C: { // SetDragDrawingProc
            cpu_.a[7] += 12;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0D: { // TrackDrag(theDrag:4, theEvent:4, theRegion:4) -> OSErr(2)
            cpu_.pop32(); // theRegion
            uint32_t evPtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t dragRef = cpu_.pop32();
            auto* sess = findSession(dragRef);
            if (!sess) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr));
                return true;
            }
            if (evPtr && evPtr + 16u <= RAM_SIZE) {
                sess->mousePt = mem_.readPoint(evPtr + 10);
            } else {
                sess->mousePt = mousePos_;
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0E: { // CountDragItems(theDrag:4, VAR numItems:4) -> OSErr(2)
            uint32_t numPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t dragRef = cpu_.pop32();
            auto* sess = findSession(dragRef);
            if (!sess) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr)); return true; }
            if (numPtr) mem_.write16(numPtr, static_cast<uint16_t>(sess->items.size()));
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0F: { // GetDragItemReferenceNumber(theDrag:4, index:2, VAR theItemRef:4) -> OSErr(2)
            uint32_t outPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint16_t index   = cpu_.pop16();
            uint32_t dragRef = cpu_.pop32();
            auto* sess = findSession(dragRef);
            if (!sess) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr)); return true; }
            if (index == 0 || index > sess->items.size()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragItemErr));
                return true;
            }
            if (outPtr) mem_.write32(outPtr, sess->items[index - 1].itemRef);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x10: { // CountDragItemFlavors(theDrag:4, itemRef:4, VAR numFlavors:4) -> OSErr(2)
            uint32_t numPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t itemRef = cpu_.pop32();
            uint32_t dragRef = cpu_.pop32();
            auto* sess = findSession(dragRef);
            if (!sess) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr)); return true; }
            auto* item = findItem(*sess, itemRef);
            if (!item) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragItemErr)); return true; }
            if (numPtr) mem_.write16(numPtr, static_cast<uint16_t>(item->flavors.size()));
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x11: { // GetFlavorType(theDrag:4, itemRef:4, index:2, VAR theType:4) -> OSErr(2)
            uint32_t typePtr = cpu_.pop32() & 0x00FFFFFFu;
            uint16_t index   = cpu_.pop16();
            uint32_t itemRef = cpu_.pop32();
            uint32_t dragRef = cpu_.pop32();
            auto* sess = findSession(dragRef);
            if (!sess) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr)); return true; }
            auto* item = findItem(*sess, itemRef);
            if (!item) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragItemErr)); return true; }
            if (index == 0 || index > item->flavors.size()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragFlavorErr));
                return true;
            }
            if (typePtr) mem_.write32(typePtr, item->flavors[index - 1].flavorType);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x12: { // GetFlavorFlags(theDrag:4, itemRef:4, type:4, VAR flags:4) -> OSErr(2)
            uint32_t flagsPtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t flavorType = cpu_.pop32();
            uint32_t itemRef    = cpu_.pop32();
            uint32_t dragRef    = cpu_.pop32();
            auto* sess = findSession(dragRef);
            if (!sess) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr)); return true; }
            auto* item = findItem(*sess, itemRef);
            if (!item) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragItemErr)); return true; }
            auto* fl = findFlavor(*item, flavorType);
            if (!fl) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragFlavorErr)); return true; }
            if (flagsPtr) mem_.write32(flagsPtr, fl->flags);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x13: { // GetFlavorDataSize(theDrag:4, itemRef:4, type:4, VAR dataSize:4) -> OSErr(2)
            uint32_t sizePtr    = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t flavorType = cpu_.pop32();
            uint32_t itemRef    = cpu_.pop32();
            uint32_t dragRef    = cpu_.pop32();
            auto* sess = findSession(dragRef);
            if (!sess) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr)); return true; }
            auto* item = findItem(*sess, itemRef);
            if (!item) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragItemErr)); return true; }
            auto* fl = findFlavor(*item, flavorType);
            if (!fl) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragFlavorErr)); return true; }
            if (sizePtr) mem_.write32(sizePtr, static_cast<uint32_t>(fl->data.size()));
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x14: { // GetFlavorData(theDrag:4, itemRef:4, type:4, dataPtr:4, VAR dataSize:4, dataOffset:4) -> OSErr(2)
            uint32_t dataOffset = cpu_.pop32();
            uint32_t sizePtr    = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t dataPtr    = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t flavorType = cpu_.pop32();
            uint32_t itemRef    = cpu_.pop32();
            uint32_t dragRef    = cpu_.pop32();
            auto* sess = findSession(dragRef);
            if (!sess) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr)); return true; }
            auto* item = findItem(*sess, itemRef);
            if (!item) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragItemErr)); return true; }
            auto* fl = findFlavor(*item, flavorType);
            if (!fl) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragFlavorErr)); return true; }
            uint32_t req = sizePtr ? mem_.read32(sizePtr) : 0u;
            uint32_t avail = (dataOffset < fl->data.size()) ? static_cast<uint32_t>(fl->data.size() - dataOffset) : 0u;
            uint32_t toCopy = std::min(req, avail);
            if (dataPtr && toCopy > 0 && dataPtr + toCopy <= RAM_SIZE) {
                mem_.writeBytes(dataPtr, fl->data.data() + dataOffset, toCopy);
            }
            if (sizePtr) mem_.write32(sizePtr, toCopy);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x15: { // GetDragItemBounds(theDrag:4, itemRef:4, VAR bounds:4) -> OSErr(2)
            uint32_t rPtr    = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t itemRef = cpu_.pop32();
            uint32_t dragRef = cpu_.pop32();
            auto* sess = findSession(dragRef);
            if (!sess) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr)); return true; }
            auto* item = findItem(*sess, itemRef);
            if (!item) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragItemErr)); return true; }
            if (rPtr) mem_.writeRect(rPtr, item->bounds);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x16: { // SetDragItemBounds(theDrag:4, itemRef:4, bounds:4) -> OSErr(2)
            uint32_t rPtr    = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t itemRef = cpu_.pop32();
            uint32_t dragRef = cpu_.pop32();
            auto* sess = findSession(dragRef);
            if (!sess) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr)); return true; }
            auto* item = findItem(*sess, itemRef);
            if (!item) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragItemErr)); return true; }
            if (rPtr) item->bounds = mem_.readRect(rPtr);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x19: { // GetDragAttributes(theDrag:4, VAR flags:4) -> OSErr(2)
            uint32_t flagsPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t dragRef  = cpu_.pop32();
            auto* sess = findSession(dragRef);
            if (!sess) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr)); return true; }
            if (flagsPtr) mem_.write32(flagsPtr, sess->attrs);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x1A: { // GetDragMouse(theDrag:4, VAR mouse:4, VAR pinned:4) -> OSErr(2)
            uint32_t pinnedPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t mousePtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t dragRef   = cpu_.pop32();
            auto* sess = findSession(dragRef);
            if (!sess) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr)); return true; }
            if (mousePtr) mem_.writePoint(mousePtr, sess->mousePt);
            if (pinnedPtr) mem_.writePoint(pinnedPtr, sess->mousePt);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x1B: { // SetDragMouse(theDrag:4, globalPinnedMouse:4) -> OSErr(2)
            uint32_t ptVal   = cpu_.pop32();
            uint32_t dragRef = cpu_.pop32();
            auto* sess = findSession(dragRef);
            if (!sess) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr)); return true; }
            sess->mousePt = {static_cast<int16_t>((ptVal >> 16) & 0xFFFFu),
                             static_cast<int16_t>(ptVal & 0xFFFFu)};
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x1C: { // GetDragOrigin(theDrag:4, VAR globalInitialMouse:4) -> OSErr(2)
            uint32_t ptPtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t dragRef = cpu_.pop32();
            auto* sess = findSession(dragRef);
            if (!sess) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr)); return true; }
            if (ptPtr) mem_.writePoint(ptPtr, sess->mousePt);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x1D: { // GetDragModifiers(theDrag:4, VAR mods:4, VAR downMods:4, VAR upMods:4) -> OSErr(2)
            uint32_t upPtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t downPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t modsPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t dragRef = cpu_.pop32();
            if (!findSession(dragRef)) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr)); return true; }
            if (modsPtr) mem_.write16(modsPtr, curModifiers_);
            if (downPtr) mem_.write16(downPtr, curModifiers_);
            if (upPtr)   mem_.write16(upPtr, curModifiers_);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x27: { // SetDragImage(theDrag:4, pm:4, rgn:4, offset:4, flags:4) -> OSErr(2)
            cpu_.a[7] += 20;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x28: { // ChangeDragBehaviors(theDrag:4, set:4, clear:4) -> OSErr(2)
            cpu_.a[7] += 12;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        default: {
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(kBadDragRefErr));
            return true;
        }
    }
}

bool Toolbox::handlePack6Intl() {
    // Classic Mac OS 7.5.5 International Utilities Package (_Pack6 / 0xA9ED):
    // 16-bit routine selector popped from stack.
    uint16_t sel = cpu_.pop16();

    auto decodeMacDate = [](uint32_t macSecs, int& year, int& mon, int& day,
                            int& hour, int& min, int& sec, int& dow) {
        uint64_t totalDays = macSecs / 86400u;
        uint32_t rem = macSecs % 86400u;
        hour = static_cast<int>(rem / 3600u);
        min  = static_cast<int>((rem % 3600u) / 60u);
        sec  = static_cast<int>(rem % 60u);
        dow  = static_cast<int>((totalDays + 5u) % 7u); // Jan 1, 1904 = Friday (5)
        int y = 1904;
        auto isLeap = [](int yr) { return (yr % 4 == 0) && (yr % 100 != 0 || yr % 400 == 0); };
        while (true) {
            uint64_t yd = isLeap(y) ? 366u : 365u;
            if (totalDays < yd) break;
            totalDays -= yd;
            ++y;
        }
        static constexpr int kMonDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        int m = 0;
        while (m < 11) {
            int md = kMonDays[m] + ((m == 1 && isLeap(y)) ? 1 : 0);
            if (totalDays < static_cast<uint64_t>(md)) break;
            totalDays -= static_cast<uint64_t>(md);
            ++m;
        }
        year = y;
        mon  = m + 1;
        day  = static_cast<int>(totalDays) + 1;
    };

    auto formatMacDate = [&](uint32_t macSecs, uint16_t formRaw) -> std::string {
        int y = 1904, m = 1, d = 1, hh = 0, mm = 0, ss = 0, dow = 5;
        decodeMacDate(macSecs, y, m, d, hh, mm, ss, dow);
        // Handle both Pascal high-byte DateForm (0x0100/0x0200) and low-byte (1/2)
        int form = 0;
        if (formRaw == 1u || formRaw == 0x0100u) form = 1;      // longDate
        else if (formRaw == 2u || formRaw == 0x0200u) form = 2; // abbrevDate
        static const char* const kDaysFull[7] = {
            "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"
        };
        static const char* const kDaysAbbr[7] = {
            "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"
        };
        static const char* const kMonsFull[12] = {
            "January", "February", "March", "April", "May", "June",
            "July", "August", "September", "October", "November", "December"
        };
        static const char* const kMonsAbbr[12] = {
            "Jan", "Feb", "Mar", "Apr", "May", "Jun",
            "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
        };
        char buf[96];
        if (form == 1) {
            std::snprintf(buf, sizeof(buf), "%s, %s %d, %d",
                          kDaysFull[dow % 7], kMonsFull[(m - 1) % 12], d, y);
        } else if (form == 2) {
            std::snprintf(buf, sizeof(buf), "%s, %s %d, %d",
                          kDaysAbbr[dow % 7], kMonsAbbr[(m - 1) % 12], d, y);
        } else {
            std::snprintf(buf, sizeof(buf), "%d/%d/%02d", m, d, y % 100);
        }
        return std::string(buf);
    };

    auto formatMacTime = [&](uint32_t macSecs, bool wantSec) -> std::string {
        int y = 1904, m = 1, d = 1, hh = 0, mm = 0, ss = 0, dow = 5;
        decodeMacDate(macSecs, y, m, d, hh, mm, ss, dow);
        const char* ampm = (hh >= 12) ? "PM" : "AM";
        int h12 = hh % 12;
        if (h12 == 0) h12 = 12;
        char buf[48];
        if (wantSec) std::snprintf(buf, sizeof(buf), "%d:%02d:%02d %s", h12, mm, ss, ampm);
        else         std::snprintf(buf, sizeof(buf), "%d:%02d %s", h12, mm, ampm);
        return std::string(buf);
    };

    auto primaryWeight = [](uint8_t c) -> uint8_t {
        if (c >= 'a' && c <= 'z') return static_cast<uint8_t>(c - 32);
        if (c == 0x80 || c == 0x81 || c == 0x87 || c == 0x88 || c == 0x89 || c == 0x8A || c == 0x8B || c == 0x8C || c == 0xCB || c == 0xCC || c == 0xE5 || c == 0xE7) return 'A';
        if (c == 0x82 || c == 0x8D) return 'C';
        if (c == 0x83 || c == 0x8E || c == 0x8F || c == 0x90 || c == 0x91 || c == 0xE6 || c == 0xE8 || c == 0xE9) return 'E';
        if (c == 0x92 || c == 0x93 || c == 0x94 || c == 0x95 || c == 0xEA || c == 0xEB || c == 0xEC || c == 0xED) return 'I';
        if (c == 0x84 || c == 0x96) return 'N';
        if (c == 0x85 || c == 0x97 || c == 0x98 || c == 0x99 || c == 0x9A || c == 0x9B || c == 0xCD || c == 0xEE || c == 0xEF || c == 0xF1) return 'O';
        if (c == 0x86 || c == 0x9C || c == 0x9D || c == 0x9E || c == 0x9F || c == 0xF2 || c == 0xF3 || c == 0xF4) return 'U';
        return c;
    };

    auto compareIntlBytes = [&](uint32_t aPtr, uint32_t bPtr, int16_t aLen, int16_t bLen, bool primaryOnly) -> int16_t {
        aPtr &= 0x00FFFFFFu;
        bPtr &= 0x00FFFFFFu;
        int nA = std::max<int>(0, aLen);
        int nB = std::max<int>(0, bLen);
        int minN = std::min(nA, nB);
        int secondaryDiff = 0;
        for (int i = 0; i < minN; ++i) {
            uint8_t ca = (aPtr && aPtr + static_cast<uint32_t>(i) < RAM_SIZE) ? mem_.read8(aPtr + static_cast<uint32_t>(i)) : 0;
            uint8_t cb = (bPtr && bPtr + static_cast<uint32_t>(i) < RAM_SIZE) ? mem_.read8(bPtr + static_cast<uint32_t>(i)) : 0;
            uint8_t pa = primaryWeight(ca);
            uint8_t pb = primaryWeight(cb);
            if (pa != pb) return (pa < pb) ? -1 : 1;
            if (!primaryOnly && secondaryDiff == 0 && ca != cb) {
                secondaryDiff = (ca < cb) ? -1 : 1;
            }
        }
        if (nA != nB) return (nA < nB) ? -1 : 1;
        return primaryOnly ? 0 : static_cast<int16_t>(secondaryDiff);
    };

    switch (sel) {
        case 0x0000u: { // IUDateString(dateTime:4, form:2, result:4)
            uint32_t resPtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint16_t formRaw  = cpu_.pop16();
            uint32_t dateTime = cpu_.pop32();
            if (resPtr) mem_.writePString(resPtr, formatMacDate(dateTime, formRaw));
            return true;
        }
        case 0x0002u: { // IUTimeString(dateTime:4, wantSeconds:2, result:4)
            uint32_t resPtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint16_t wantRaw  = cpu_.pop16();
            uint32_t dateTime = cpu_.pop32();
            if (resPtr) mem_.writePString(resPtr, formatMacTime(dateTime, wantRaw != 0));
            return true;
        }
        case 0x0004u: { // IUMetric() -> Boolean(2)
            mem_.write16(cpu_.a[7], 0x0000u); // US Imperial (false)
            return true;
        }
        case 0x0006u: { // IUGetIntl(theID:2) -> Handle(4)
            cpu_.pop16(); // theID
            if (!intl0Handle_) {
                intl0Handle_ = mem_.newHandle(32, true);
                if (uint32_t p = intl0Handle_ ? mem_.derefHandle(intl0Handle_) : 0) {
                    mem_.write8(p + 0, '.');  // decimalPt
                    mem_.write8(p + 1, ',');  // thousSep
                    mem_.write8(p + 2, ',');  // listSep
                    mem_.write8(p + 3, '$');  // currSym1
                    mem_.write8(p + 7, '/');  // dateSep
                    mem_.write8(p + 8, ':');  // timeSep
                }
            }
            mem_.write32(cpu_.a[7], intl0Handle_);
            return true;
        }
        case 0x0008u: { // IUSetIntl(refNum:2, theID:2, intlHandle:4)
            cpu_.a[7] += 8;
            return true;
        }
        case 0x000Au: // IUMagString(aPtr:4, bPtr:4, aLen:2, bLen:2) -> int16(2)
        case 0x000Cu: { // IUMagIDString(aPtr:4, bPtr:4, aLen:2, bLen:2) -> int16(2)
            int16_t bLen = static_cast<int16_t>(cpu_.pop16());
            int16_t aLen = static_cast<int16_t>(cpu_.pop16());
            uint32_t bPtr = cpu_.pop32();
            uint32_t aPtr = cpu_.pop32();
            int16_t r = compareIntlBytes(aPtr, bPtr, aLen, bLen, sel == 0x000Cu);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(r));
            return true;
        }
        case 0x000Eu: { // IUDatePString(dateTime:4, form:2, result:4, intlParam:4)
            cpu_.pop32(); // intlParam
            uint32_t resPtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint16_t formRaw  = cpu_.pop16();
            uint32_t dateTime = cpu_.pop32();
            if (resPtr) mem_.writePString(resPtr, formatMacDate(dateTime, formRaw));
            return true;
        }
        case 0x0010u: { // IUTimePString(dateTime:4, wantSeconds:2, result:4, intlParam:4)
            cpu_.pop32(); // intlParam
            uint32_t resPtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint16_t wantRaw  = cpu_.pop16();
            uint32_t dateTime = cpu_.pop32();
            if (resPtr) mem_.writePString(resPtr, formatMacTime(dateTime, wantRaw != 0));
            return true;
        }
        case 0x0014u: { // IULDateString(longDateTimePtr:4, form:2, result:4, intlParam:4)
            cpu_.pop32(); // intlParam
            uint32_t resPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint16_t formRaw = cpu_.pop16();
            uint32_t ldtPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t secs    = (ldtPtr && ldtPtr + 8u <= RAM_SIZE) ? mem_.read32(ldtPtr + 4) : 0u;
            if (resPtr) mem_.writePString(resPtr, formatMacDate(secs, formRaw));
            return true;
        }
        case 0x0016u: { // IULTimeString(longDateTimePtr:4, wantSeconds:2, result:4, intlParam:4)
            cpu_.pop32(); // intlParam
            uint32_t resPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint16_t wantRaw = cpu_.pop16();
            uint32_t ldtPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t secs    = (ldtPtr && ldtPtr + 8u <= RAM_SIZE) ? mem_.read32(ldtPtr + 4) : 0u;
            if (resPtr) mem_.writePString(resPtr, formatMacTime(secs, wantRaw != 0));
            return true;
        }
        case 0x0018u: // IUClearCache()
            return true;
        case 0x001Au: // IUMagPString(aPtr:4, bPtr:4, aLen:2, bLen:2, itl2Handle:4) -> int16(2)
        case 0x001Cu: { // IUMagIDPString(aPtr:4, bPtr:4, aLen:2, bLen:2, itl2Handle:4) -> int16(2)
            cpu_.pop32(); // itl2Handle
            int16_t bLen = static_cast<int16_t>(cpu_.pop16());
            int16_t aLen = static_cast<int16_t>(cpu_.pop16());
            uint32_t bPtr = cpu_.pop32();
            uint32_t aPtr = cpu_.pop32();
            int16_t r = compareIntlBytes(aPtr, bPtr, aLen, bLen, sel == 0x001Cu);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(r));
            return true;
        }
        case 0x001Eu: // IUScriptOrder(script1:2, script2:2) -> int16(2)
        case 0x0020u: { // IULangOrder(lang1:2, lang2:2) -> int16(2)
            int16_t b = static_cast<int16_t>(cpu_.pop16());
            int16_t a = static_cast<int16_t>(cpu_.pop16());
            int16_t r = (a < b) ? -1 : ((a > b) ? 1 : 0);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(r));
            return true;
        }
        case 0x0022u: { // IUTextOrder(aPtr:4, bPtr:4, aLen:2, bLen:2, aScript:2, bScript:2, aLang:2, bLang:2) -> int16(2)
            cpu_.a[7] += 8; // aScript, bScript, aLang, bLang
            int16_t bLen = static_cast<int16_t>(cpu_.pop16());
            int16_t aLen = static_cast<int16_t>(cpu_.pop16());
            uint32_t bPtr = cpu_.pop32();
            uint32_t aPtr = cpu_.pop32();
            int16_t r = compareIntlBytes(aPtr, bPtr, aLen, bLen, false);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(r));
            return true;
        }
        default:
            return true;
    }
}

void Toolbox::resetThreadsState() {
    threads_.clear();
    MacThreadRecord appThread;
    appThread.id = 2;    // kApplicationThreadID
    appThread.style = 1; // kCooperativeThread
    appThread.stackSize = 32768;
    appThread.state = 2; // kRunningThreadState
    threads_[2] = appThread;
    currentThreadId_ = 2;
    nextThreadId_ = 3;
    threadCriticalDepth_ = 0;
    threadPoolCount_ = 0;
}

bool Toolbox::handlePack14Help() {
    // Mac OS 7.5.5 Balloon Help Manager (_Pack14 / 0xA830)
    // D0.W = (paramWords << 8) | lowSelector
    uint16_t sel = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
    uint8_t lowSel = static_cast<uint8_t>(sel & 0xFFu);

    auto ensureHelpMenu = [&]() -> uint32_t {
        if (hmHelpMenuHandle_) return hmHelpMenuHandle_;
        uint32_t h = mem_.newHandle(48, true);
        if (h) {
            if (uint32_t p = mem_.derefHandle(h)) {
                mem_.write16(p + 0, static_cast<uint16_t>(static_cast<int16_t>(-16490))); // kHMHelpMenuID
                mem_.write16(p + 2, 140);
                mem_.write16(p + 4, 48);
                mem_.write32(p + 6, 0);
                mem_.write32(p + 10, 0xFFFFFFFFu);
                mem_.writePString(p + 14, "?");
            }
            HLEMenu hm;
            hm.handle = h;
            hm.menuID = -16490;
            hm.title = "?";
            HLEMenuItem it1; it1.text = "About Balloon Help..."; it1.enabled = true;
            HLEMenuItem it2; it2.text = "-"; it2.enabled = false; it2.isSeparator = true;
            HLEMenuItem it3; it3.text = "Show Balloons"; it3.enabled = true;
            hm.items.push_back(std::move(it1));
            hm.items.push_back(std::move(it2));
            hm.items.push_back(std::move(it3));
            menus_.push_back(std::move(hm));
            hmHelpMenuHandle_ = h;
        }
        return hmHelpMenuHandle_;
    };

    auto ensureBalloonWindow = [&]() -> uint32_t {
        if (hmBalloonWindowPtr_) return hmBalloonWindowPtr_;
        uint32_t wp = mem_.newPtr(160, true);
        if (wp) {
            mem_.writeRect(wp + 16, hmBalloonRect_);
            mem_.write16(wp + 108, 2); // windowKind = system/help
            mem_.write8(wp + 110, 1);  // visible
            hmBalloonWindowPtr_ = wp;
        }
        return hmBalloonWindowPtr_;
    };

    switch (lowSel) {
        case 0x00u: { // HMGetHelpMenuHandle(VAR mh:4) -> OSErr(2) [0x0200]
            uint32_t mhOut = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t h = ensureHelpMenu();
            if (mhOut && mhOut + 4u <= RAM_SIZE) mem_.write32(mhOut, h);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x01u: { // HMShowBalloon(inHelpMessage:4, inTip:4, inHotRect:4, inTipProc:4, inWindowProcID:2, inBalloonVariant:2, inMethod:2) -> OSErr(2) [0x0B01]
            cpu_.pop16(); // inMethod
            cpu_.pop16(); // inBalloonVariant
            cpu_.pop16(); // inWindowProcID
            cpu_.pop32(); // inTipProc
            cpu_.pop32(); // inHotRect
            uint32_t tipVal = cpu_.pop32();
            uint32_t msgPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (!hmBalloonsEnabled_) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-850))); // hmHelpDisabled
                return true;
            }
            std::string txt;
            if (msgPtr && msgPtr + 6u <= RAM_SIZE) {
                int16_t msgType = static_cast<int16_t>(mem_.read16(msgPtr));
                if (msgType == 1) { // khmmString
                    txt = mem_.readPString(msgPtr + 2);
                } else if (msgType == 3) { // khmmStringRes
                    int16_t resId = static_cast<int16_t>(mem_.read16(msgPtr + 2));
                    int16_t idx   = static_cast<int16_t>(mem_.read16(msgPtr + 4));
                    if (uint32_t sh = loadResourceHandle(fourCC("STR#"), resId)) {
                        uint32_t sp = mem_.derefHandle(sh) & 0x00FFFFFFu;
                        uint32_t sz = mem_.getHandleSize(sh);
                        if (sp && sz >= 2 && idx >= 1) {
                            uint16_t cnt = mem_.read16(sp);
                            uint32_t off = 2;
                            for (uint16_t i = 1; i <= cnt && off < sz; ++i) {
                                uint8_t slen = mem_.read8(sp + off);
                                if (i == static_cast<uint16_t>(idx)) {
                                    txt = mem_.readPString(sp + off);
                                    break;
                                }
                                off += 1u + slen;
                            }
                        }
                    }
                } else if (msgType == 5) { // khmmTEHandle
                    txt = teReadText(mem_.read32(msgPtr + 2));
                } else if (msgType == 7) { // khmmStringHandle
                    uint32_t sh = mem_.read32(msgPtr + 2);
                    if (uint32_t sp = sh ? (mem_.derefHandle(sh) & 0x00FFFFFFu) : 0) {
                        txt = mem_.readPString(sp);
                    }
                }
            }
            int16_t tipV = static_cast<int16_t>((tipVal >> 16) & 0xFFFFu);
            int16_t tipH = static_cast<int16_t>(tipVal & 0xFFFFu);
            int w = std::clamp<int>(BitmapFonts::stringWidth(FONT_GENEVA, txt.empty() ? "Help" : txt) + 18, 60, 260);
            int h = 24;
            int left = std::clamp<int>(tipH, 4, std::max<int>(4, qd_.screenWidth() - w - 4));
            int top  = std::clamp<int>(tipV - h - 6, 22, std::max<int>(22, qd_.screenHeight() - h - 4));
            hmBalloonRect_ = {static_cast<int16_t>(top), static_cast<int16_t>(left),
                              static_cast<int16_t>(top + h), static_cast<int16_t>(left + w)};
            hmBalloonText_ = txt;
            hmBalloonVisible_ = true;
            uint32_t wp = ensureBalloonWindow();
            if (wp) mem_.writeRect(wp + 16, hmBalloonRect_);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x02u: { // HMRemoveBalloon() -> OSErr(2) [0x0002]
            if (!hmBalloonVisible_) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-853))); // hmNoBalloonUp
                return true;
            }
            hmBalloonVisible_ = false;
            hmBalloonText_.clear();
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x03u: { // HMGetBalloons() -> Boolean(2) [0x0003]
            mem_.write16(cpu_.a[7], hmBalloonsEnabled_ ? 0x0100u : 0x0000u);
            return true;
        }
        case 0x04u: { // HMSetBalloons(flag:2) -> OSErr(2) [0x0104]
            uint16_t flag = cpu_.pop16();
            hmBalloonsEnabled_ = (flag != 0);
            if (!hmBalloonsEnabled_) {
                hmBalloonVisible_ = false;
                hmBalloonText_.clear();
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x05u: { // HMShowMenuBalloon(...) -> OSErr(2) [0x0E05] (28 bytes)
            cpu_.a[7] += 28;
            if (!hmBalloonsEnabled_) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-850)));
                return true;
            }
            hmBalloonVisible_ = true;
            ensureBalloonWindow();
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x07u: { // HMIsBalloon() -> Boolean(2) [0x0007]
            mem_.write16(cpu_.a[7], hmBalloonVisible_ ? 0x0100u : 0x0000u);
            return true;
        }
        case 0x08u: { // HMSetFont(font:2) -> OSErr(2) [0x0108]
            hmFont_ = static_cast<int16_t>(cpu_.pop16());
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x09u: { // HMSetFontSize(fontSize:2) -> OSErr(2) [0x0109]
            hmFontSize_ = cpu_.pop16();
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0Au: { // HMGetFont(VAR font:4) -> OSErr(2) [0x020A]
            uint32_t outP = cpu_.pop32() & 0x00FFFFFFu;
            if (outP && outP + 2u <= RAM_SIZE) mem_.write16(outP, static_cast<uint16_t>(hmFont_));
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0Bu: { // HMGetFontSize(VAR fontSize:4) -> OSErr(2) [0x020B]
            uint32_t outP = cpu_.pop32() & 0x00FFFFFFu;
            if (outP && outP + 2u <= RAM_SIZE) mem_.write16(outP, hmFontSize_);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0Cu: { // HMSetDialogResID(resID:2) -> OSErr(2) [0x010C]
            hmDialogResID_ = static_cast<int16_t>(cpu_.pop16());
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0Du: { // HMSetMenuResID(menuID:2, resID:2) -> OSErr(2) [0x020D]
            int16_t resID = static_cast<int16_t>(cpu_.pop16());
            int16_t menuID = static_cast<int16_t>(cpu_.pop16());
            hmMenuResIDs_[menuID] = resID;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0Eu: { // HMBalloonRect(inMessage:4, VAR outRect:4) -> OSErr(2) [0x040E]
            uint32_t outRect = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop32(); // inMessage
            if (outRect && outRect + 8u <= RAM_SIZE) mem_.writeRect(outRect, {0, 0, 24, 160});
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x13u: { // HMGetDialogResID(VAR resID:4) -> OSErr(2) [0x0213]
            uint32_t outP = cpu_.pop32() & 0x00FFFFFFu;
            if (outP && outP + 2u <= RAM_SIZE) mem_.write16(outP, static_cast<uint16_t>(hmDialogResID_));
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x14u: { // HMGetMenuResID(menuID:2, VAR resID:4) -> OSErr(2) [0x0314]
            uint32_t outP = cpu_.pop32() & 0x00FFFFFFu;
            int16_t menuID = static_cast<int16_t>(cpu_.pop16());
            int16_t resID = -1;
            if (auto it = hmMenuResIDs_.find(menuID); it != hmMenuResIDs_.end()) resID = it->second;
            if (outP && outP + 2u <= RAM_SIZE) mem_.write16(outP, static_cast<uint16_t>(resID));
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x15u: { // HMGetBalloonWindow(VAR window:4) -> OSErr(2) [0x0215]
            uint32_t outP = cpu_.pop32() & 0x00FFFFFFu;
            if (outP && outP + 4u <= RAM_SIZE) mem_.write32(outP, hmBalloonVisible_ ? hmBalloonWindowPtr_ : 0u);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        default: {
            uint32_t paramWords = (sel >> 8) & 0xFFu;
            cpu_.a[7] += paramWords * 2u;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
    }
}

bool Toolbox::handleEditionMgr() {
    // Mac OS 7.5.5 Edition Manager (_EditionMgr / 0xA82D)
    // D0.W = (paramWords << 8) | lowSelector
    // Note: EditionRefNum is Handle (32-bit); stSubscriber = 0x01, stPublisher = 0x0A.
    uint16_t sel = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
    uint8_t lowSel = static_cast<uint8_t>(sel & 0xFFu);

    auto makeKey = [](int16_t vRef, int32_t parID, const std::string& name) -> std::string {
        std::string lower = name;
        for (char& ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return std::to_string(vRef) + ":" + std::to_string(parID) + ":" + lower;
    };
    auto readSpec = [&](uint32_t specPtr, int16_t& vRef, int32_t& parID, std::string& name) -> bool {
        specPtr &= 0x00FFFFFFu;
        if (!specPtr || specPtr + 7u > RAM_SIZE) return false;
        vRef  = static_cast<int16_t>(mem_.read16(specPtr + 0));
        parID = static_cast<int32_t>(mem_.read32(specPtr + 2));
        name  = mem_.readPString(specPtr + 6);
        if (vRef == 0) vRef = MacVFS::DEFAULT_VREFNUM;
        if (parID == 0) parID = MacVFS::ROOT_DIR_ID;
        return !name.empty();
    };
    auto macNow = [&]() -> uint32_t {
        return static_cast<uint32_t>(std::time(nullptr)) + 2082844800u;
    };

    switch (lowSel) {
        case 0x00u: { // InitEditionPack / InitEditionPackVersion(curVers:2) -> OSErr(2) [0x0100]
            cpu_.pop16(); // curVers (0x0011)
            editionMgrInited_ = true;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x02u: { // NewSection(container:4, sectionDoc:4, kind:2, sectionID:4, initialMode:2, VAR sectionH:4) -> OSErr(2) [0x0A02]
            uint32_t secOut    = cpu_.pop32() & 0x00FFFFFFu;
            int16_t  initMode  = static_cast<int16_t>(cpu_.pop16());
            int32_t  sectionID = static_cast<int32_t>(cpu_.pop32());
            uint16_t kindWord  = cpu_.pop16();
            uint32_t docPtr    = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t contPtr   = cpu_.pop32() & 0x00FFFFFFu;
            int8_t kind = (kindWord & 0xFF00u)
                ? static_cast<int8_t>((kindWord >> 8) & 0xFFu)
                : static_cast<int8_t>(kindWord & 0xFFu);

            EditionSectionInfo info;
            readSpec(contPtr, info.vRefNum, info.parID, info.fileName);
            readSpec(docPtr, info.docVRef, info.docParID, info.docName);
            info.kind = kind;
            info.mode = initMode;
            info.sectionID = sectionID;
            info.mdDate = macNow();
            info.registered = false;

            uint32_t secH = mem_.newHandle(36, true);
            if (!secH) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-108))); // memFullErr
                return true;
            }
            info.handle = secH;
            uint32_t aliasH = mem_.newHandle(32, true);
            if (uint32_t sp = mem_.derefHandle(secH)) {
                mem_.write8(sp + 0, 1); // version = 1
                mem_.write8(sp + 1, static_cast<uint8_t>(info.kind));
                mem_.write16(sp + 2, static_cast<uint16_t>(info.mode));
                mem_.write32(sp + 4, info.mdDate);
                mem_.write32(sp + 8, static_cast<uint32_t>(info.sectionID));
                mem_.write32(sp + 16, aliasH);
            }
            editionSections_[secH & 0x00FFFFFFu] = std::move(info);
            if (secOut && secOut + 4u <= RAM_SIZE) mem_.write32(secOut, secH);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x04u: { // RegisterSection(sectionDoc:4, sectionH:4, VAR aliasWasUpdated:4) -> OSErr(2) [0x0604]
            uint32_t updPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t secH   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t docPtr = cpu_.pop32() & 0x00FFFFFFu;
            auto it = editionSections_.find(secH);
            if (it == editionSections_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-454))); // notRegisteredSectionErr
                return true;
            }
            if (docPtr) readSpec(docPtr, it->second.docVRef, it->second.docParID, it->second.docName);
            it->second.registered = true;
            if (updPtr && updPtr < RAM_SIZE) mem_.write8(updPtr, 0);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x06u: { // UnRegisterSection(sectionH:4) -> OSErr(2) [0x0206]
            uint32_t secH = cpu_.pop32() & 0x00FFFFFFu;
            auto it = editionSections_.find(secH);
            if (it == editionSections_.end() || !it->second.registered) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-454)));
                return true;
            }
            it->second.registered = false;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x08u: { // IsRegisteredSection(sectionH:4) -> OSErr(2) [0x0208]
            uint32_t secH = cpu_.pop32() & 0x00FFFFFFu;
            auto it = editionSections_.find(secH);
            int16_t err = (it != editionSections_.end() && it->second.registered) ? 0 : -454;
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
            return true;
        }
        case 0x0Cu: { // AssociateSection(sectionH:4, newSectionDoc:4) -> OSErr(2) [0x040C]
            uint32_t docPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t secH   = cpu_.pop32() & 0x00FFFFFFu;
            auto it = editionSections_.find(secH);
            if (it == editionSections_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-454)));
                return true;
            }
            if (docPtr) readSpec(docPtr, it->second.docVRef, it->second.docParID, it->second.docName);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0Eu: { // CreateEditionContainerFile(editionFile:4, fdCreator:4, script:2) -> OSErr(2) [0x050E]
            cpu_.pop16(); // editionFileNameScript
            uint32_t creator = cpu_.pop32();
            uint32_t specPtr = cpu_.pop32() & 0x00FFFFFFu;
            int16_t vRef = MacVFS::DEFAULT_VREFNUM;
            int32_t parID = MacVFS::ROOT_DIR_ID;
            std::string name;
            if (!readSpec(specPtr, vRef, parID, name)) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-50))); // paramErr
                return true;
            }
            std::string key = makeKey(vRef, parID, name);
            EditionContainerData cd;
            cd.crDate = cd.mdDate = macNow();
            cd.creator = creator;
            cd.type = fourCC("edtp");
            editionContainers_[key] = std::move(cd);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x10u: { // DeleteEditionContainerFile(editionFile:4) -> OSErr(2) [0x0210]
            uint32_t specPtr = cpu_.pop32() & 0x00FFFFFFu;
            int16_t vRef = MacVFS::DEFAULT_VREFNUM;
            int32_t parID = MacVFS::ROOT_DIR_ID;
            std::string name;
            if (!readSpec(specPtr, vRef, parID, name)) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-43))); // fnfErr
                return true;
            }
            std::string key = makeKey(vRef, parID, name);
            auto it = editionContainers_.find(key);
            if (it == editionContainers_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-43)));
                return true;
            }
            editionContainers_.erase(it);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x12u: { // OpenEdition(subscriberSectionH:4, VAR refNum:4) -> OSErr(2) [0x0412]
            uint32_t refOut = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t secH   = cpu_.pop32() & 0x00FFFFFFu;
            auto sit = editionSections_.find(secH);
            if (sit == editionSections_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-454)));
                return true;
            }
            std::string key = makeKey(sit->second.vRefNum, sit->second.parID, sit->second.fileName);
            if (editionContainers_.find(key) == editionContainers_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-43))); // fnfErr
                return true;
            }
            uint32_t refH = mem_.newHandle(16, true);
            OpenEditionHandle oh;
            oh.refNum = refH;
            oh.key = key;
            oh.forWrite = false;
            oh.sectionHandle = secH;
            openEditions_[refH & 0x00FFFFFFu] = std::move(oh);
            if (refOut && refOut + 4u <= RAM_SIZE) mem_.write32(refOut, refH);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x14u: { // OpenNewEdition(publisherSectionH:4, fdCreator:4, pubDoc:4, VAR refNum:4) -> OSErr(2) [0x0814]
            uint32_t refOut  = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop32(); // publisherSectionDocument
            uint32_t creator = cpu_.pop32();
            uint32_t secH    = cpu_.pop32() & 0x00FFFFFFu;
            auto sit = editionSections_.find(secH);
            if (sit == editionSections_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-454)));
                return true;
            }
            std::string key = makeKey(sit->second.vRefNum, sit->second.parID, sit->second.fileName);
            auto& cd = editionContainers_[key];
            if (cd.crDate == 0) cd.crDate = macNow();
            if (creator) cd.creator = creator;
            if (cd.type == 0) cd.type = fourCC("edtp");
            uint32_t refH = mem_.newHandle(16, true);
            OpenEditionHandle oh;
            oh.refNum = refH;
            oh.key = key;
            oh.forWrite = true;
            oh.sectionHandle = secH;
            openEditions_[refH & 0x00FFFFFFu] = std::move(oh);
            if (refOut && refOut + 4u <= RAM_SIZE) mem_.write32(refOut, refH);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x16u: { // CloseEdition(whichEdition:4, successful:2) -> OSErr(2) [0x0316]
            uint16_t okWord = cpu_.pop16();
            uint32_t refH   = cpu_.pop32() & 0x00FFFFFFu;
            bool successful = (okWord != 0);
            auto it = openEditions_.find(refH);
            if (it == openEditions_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-51))); // rfNumErr
                return true;
            }
            if (it->second.forWrite && successful) {
                auto& cd = editionContainers_[it->second.key];
                cd.formats = std::move(it->second.stagedFormats);
                cd.mdDate = macNow();
                if (auto sit = editionSections_.find(it->second.sectionHandle); sit != editionSections_.end()) {
                    sit->second.mdDate = cd.mdDate;
                    if (uint32_t sp = mem_.derefHandle(sit->second.handle)) {
                        mem_.write32(sp + 4, cd.mdDate);
                    }
                }
            }
            openEditions_.erase(it);
            if (refH) mem_.disposeHandle(refH);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x18u: { // EditionHasFormat(whichEdition:4, whichFormat:4, VAR formatSize:4) -> OSErr(2) [0x0618]
            uint32_t sizeOut = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t fmt     = cpu_.pop32();
            uint32_t refH    = cpu_.pop32() & 0x00FFFFFFu;
            auto it = openEditions_.find(refH);
            if (it == openEditions_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-51)));
                return true;
            }
            const auto& mapRef = it->second.forWrite ? it->second.stagedFormats
                                                     : editionContainers_[it->second.key].formats;
            auto fit = mapRef.find(fmt);
            if (fit == mapRef.end()) {
                if (sizeOut && sizeOut + 4u <= RAM_SIZE) mem_.write32(sizeOut, 0);
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-460))); // noTypeErr
                return true;
            }
            if (sizeOut && sizeOut + 4u <= RAM_SIZE) {
                mem_.write32(sizeOut, static_cast<uint32_t>(fit->second.size()));
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x1Au: { // ReadEdition(whichEdition:4, whichFormat:4, buffPtr:4, VAR buffLen:4) -> OSErr(2) [0x081A]
            uint32_t lenPtr  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t buffPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t fmt     = cpu_.pop32();
            uint32_t refH    = cpu_.pop32() & 0x00FFFFFFu;
            auto it = openEditions_.find(refH);
            if (it == openEditions_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-51)));
                return true;
            }
            auto cit = editionContainers_.find(it->second.key);
            if (cit == editionContainers_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-43)));
                return true;
            }
            auto fit = cit->second.formats.find(fmt);
            if (fit == cit->second.formats.end()) {
                if (lenPtr && lenPtr + 4u <= RAM_SIZE) mem_.write32(lenPtr, 0);
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-460)));
                return true;
            }
            uint32_t req = (lenPtr && lenPtr + 4u <= RAM_SIZE) ? mem_.read32(lenPtr) : 0u;
            uint32_t mark = it->second.marks[fmt];
            uint32_t avail = (mark < fit->second.size())
                ? static_cast<uint32_t>(fit->second.size() - mark) : 0u;
            uint32_t toRead = std::min(req, avail);
            if (toRead > 0 && buffPtr && buffPtr + toRead <= RAM_SIZE) {
                mem_.writeBytes(buffPtr, fit->second.data() + mark, toRead);
            }
            it->second.marks[fmt] = mark + toRead;
            if (lenPtr && lenPtr + 4u <= RAM_SIZE) mem_.write32(lenPtr, toRead);
            int16_t err = (toRead < req) ? -39 /*eofErr*/ : 0;
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
            return true;
        }
        case 0x1Cu: { // WriteEdition(whichEdition:4, whichFormat:4, buffPtr:4, buffLen:4) -> OSErr(2) [0x081C]
            uint32_t len     = cpu_.pop32();
            uint32_t buffPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t fmt     = cpu_.pop32();
            uint32_t refH    = cpu_.pop32() & 0x00FFFFFFu;
            auto it = openEditions_.find(refH);
            if (it == openEditions_.end() || !it->second.forWrite) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-51)));
                return true;
            }
            auto& vec = it->second.stagedFormats[fmt];
            uint32_t mark = it->second.marks[fmt];
            uint32_t clamped = std::min<uint32_t>(len, 1024u * 1024u);
            if (mark + clamped > vec.size()) vec.resize(mark + clamped);
            if (clamped > 0 && buffPtr && buffPtr + clamped <= RAM_SIZE) {
                mem_.readBytes(buffPtr, vec.data() + mark, clamped);
            }
            it->second.marks[fmt] = mark + clamped;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x1Eu: { // GetEditionFormatMark(whichEdition:4, whichFormat:4, VAR mark:4) -> OSErr(2) [0x061E]
            uint32_t markOut = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t fmt     = cpu_.pop32();
            uint32_t refH    = cpu_.pop32() & 0x00FFFFFFu;
            auto it = openEditions_.find(refH);
            if (it == openEditions_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-51)));
                return true;
            }
            if (markOut && markOut + 4u <= RAM_SIZE) mem_.write32(markOut, it->second.marks[fmt]);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x20u: { // SetEditionFormatMark(whichEdition:4, whichFormat:4, mark:4) -> OSErr(2) [0x0620]
            uint32_t mark = cpu_.pop32();
            uint32_t fmt  = cpu_.pop32();
            uint32_t refH = cpu_.pop32() & 0x00FFFFFFu;
            auto it = openEditions_.find(refH);
            if (it == openEditions_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-51)));
                return true;
            }
            it->second.marks[fmt] = mark;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x22u: { // GetEditionInfo(sectionH:4, VAR editionInfo:4) -> OSErr(2) [0x0422]
            uint32_t infoOut = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t secH    = cpu_.pop32() & 0x00FFFFFFu;
            auto sit = editionSections_.find(secH);
            if (sit == editionSections_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-454)));
                return true;
            }
            std::string key = makeKey(sit->second.vRefNum, sit->second.parID, sit->second.fileName);
            auto cit = editionContainers_.find(key);
            if (infoOut && infoOut + 88u <= RAM_SIZE) {
                uint32_t crDate  = (cit != editionContainers_.end()) ? cit->second.crDate : sit->second.mdDate;
                uint32_t mdDate  = (cit != editionContainers_.end()) ? cit->second.mdDate : sit->second.mdDate;
                uint32_t creator = (cit != editionContainers_.end()) ? cit->second.creator : fourCC("ttxt");
                uint32_t type    = (cit != editionContainers_.end()) ? cit->second.type : fourCC("edtp");
                mem_.write32(infoOut + 0, crDate);
                mem_.write32(infoOut + 4, mdDate);
                mem_.write32(infoOut + 8, creator);
                mem_.write32(infoOut + 12, type);
                mem_.write16(infoOut + 16, static_cast<uint16_t>(sit->second.vRefNum));
                mem_.write32(infoOut + 18, static_cast<uint32_t>(sit->second.parID));
                mem_.writePString(infoOut + 22, sit->second.fileName);
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x32u: { // NewSubscriberDialog(VAR reply:4) -> OSErr(2) [0x0232]
            uint32_t replyPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (replyPtr && replyPtr + 2u <= RAM_SIZE) {
                mem_.write8(replyPtr + 0, 1); // canceled = true
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x36u: { // NewPublisherDialog(VAR reply:4) -> OSErr(2) [0x0236]
            uint32_t replyPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (replyPtr && replyPtr + 2u <= RAM_SIZE) {
                mem_.write8(replyPtr + 0, 1); // canceled = true
                mem_.write8(replyPtr + 1, 0); // replacing = false
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x3Au: { // SectionOptionsDialog(VAR reply:4) -> OSErr(2) [0x023A]
            uint32_t replyPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (replyPtr && replyPtr + 10u <= RAM_SIZE) {
                mem_.write8(replyPtr + 0, 1); // canceled = true
                mem_.write8(replyPtr + 1, 0); // changed = false
                mem_.write32(replyPtr + 6, 0); // action = 0
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        default: {
            uint32_t paramWords = (sel >> 8) & 0xFFu;
            cpu_.a[7] += paramWords * 2u;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
    }
}

bool Toolbox::handleMovieToolbox() {
    // Mac OS 7.5.5 QuickTime Movie Toolbox (_MovieToolbox / 0xAAAA)
    // Selector in D0.W
    uint16_t sel = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
    auto setErr = [&](int16_t e) {
        moviesLastErr_ = e;
        if (e != 0 && moviesStickyErr_ == 0) moviesStickyErr_ = e;
    };
    auto findMovie = [&](uint32_t id) -> HLEMovie* {
        auto it = movies_.find(id);
        return (it != movies_.end()) ? &it->second : nullptr;
    };

    switch (sel) {
        case 0x0001u: { // EnterMovies() -> OSErr(2)
            moviesEntered_ = true;
            setErr(0);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0002u: { // ExitMovies()
            moviesEntered_ = false;
            movies_.clear();
            openMovieFiles_.clear();
            setErr(0);
            return true;
        }
        case 0x0003u: // GetMoviesError() -> OSErr(2)
        case 0x00F5u: {
            int16_t e = moviesLastErr_;
            moviesLastErr_ = 0;
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(e));
            return true;
        }
        case 0x0004u: // GetMoviesStickyError() -> OSErr(2)
        case 0x00F6u: {
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(moviesStickyErr_));
            return true;
        }
        case 0x0005u: { // MoviesTask(theMovie:4, maxMilliSecToUse:4)
            cpu_.pop32(); // maxMilliSecToUse
            uint32_t mid = cpu_.pop32();
            auto advanceMovie = [&](HLEMovie& mv) {
                if (!mv.playing || mv.done) return;
                uint32_t dtTicks = (ticks_ > mv.lastTaskTick) ? (ticks_ - mv.lastTaskTick) : 1u;
                mv.lastTaskTick = ticks_;
                int32_t step = std::max<int32_t>(1, static_cast<int32_t>((static_cast<int64_t>(dtTicks) * mv.timeScale) / 60));
                mv.timeValue += step;
                if (mv.timeValue >= mv.duration) {
                    mv.timeValue = mv.duration;
                    mv.playing = false;
                    mv.done = true;
                }
            };
            if (mid == 0) {
                for (auto& kv : movies_) advanceMovie(kv.second);
            } else if (auto* mv = findMovie(mid)) {
                advanceMovie(*mv);
            }
            setErr(0);
            return true;
        }
        case 0x0006u: { // PrerollMovie(theMovie:4, time:4, Rate:4) -> OSErr(2)
            cpu_.pop32(); // Rate
            int32_t t = static_cast<int32_t>(cpu_.pop32());
            uint32_t mid = cpu_.pop32();
            if (auto* mv = findMovie(mid)) {
                mv->timeValue = std::clamp<int32_t>(t, 0, mv->duration);
                mv->done = (mv->timeValue >= mv->duration);
                setErr(0);
                mem_.write16(cpu_.a[7], 0);
            } else {
                setErr(-2010); // invalidMovie
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-2010)));
            }
            return true;
        }
        case 0x000Bu: { // StartMovie(theMovie:4)
            uint32_t mid = cpu_.pop32();
            if (auto* mv = findMovie(mid)) {
                if (mv->timeValue >= mv->duration) mv->timeValue = 0;
                mv->playing = true;
                mv->done = false;
                mv->lastTaskTick = ticks_;
                setErr(0);
            } else {
                setErr(-2010);
            }
            return true;
        }
        case 0x000Cu: { // StopMovie(theMovie:4)
            uint32_t mid = cpu_.pop32();
            if (auto* mv = findMovie(mid)) {
                mv->playing = false;
                setErr(0);
            } else {
                setErr(-2010);
            }
            return true;
        }
        case 0x000Du: { // GoToBeginningOfMovie(theMovie:4)
            uint32_t mid = cpu_.pop32();
            if (auto* mv = findMovie(mid)) {
                mv->timeValue = 0;
                mv->done = false;
                setErr(0);
            } else {
                setErr(-2010);
            }
            return true;
        }
        case 0x000Eu: { // GoToEndOfMovie(theMovie:4)
            uint32_t mid = cpu_.pop32();
            if (auto* mv = findMovie(mid)) {
                mv->timeValue = mv->duration;
                mv->playing = false;
                mv->done = true;
                setErr(0);
            } else {
                setErr(-2010);
            }
            return true;
        }
        case 0x0015u: { // SetMovieGWorld(theMovie:4, port:4, gdh:4)
            uint32_t gdh  = cpu_.pop32();
            uint32_t port = cpu_.pop32();
            uint32_t mid  = cpu_.pop32();
            if (auto* mv = findMovie(mid)) {
                mv->gworld = port;
                mv->gdHandle = gdh;
                setErr(0);
            } else {
                setErr(-2010);
            }
            return true;
        }
        case 0x0016u: { // GetMovieGWorld(theMovie:4, VAR port:4, VAR gdh:4)
            uint32_t gdhOut  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t portOut = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t mid     = cpu_.pop32();
            if (auto* mv = findMovie(mid)) {
                if (portOut && portOut + 4u <= RAM_SIZE) mem_.write32(portOut, mv->gworld);
                if (gdhOut && gdhOut + 4u <= RAM_SIZE)   mem_.write32(gdhOut, mv->gdHandle);
                setErr(0);
            } else {
                if (portOut && portOut + 4u <= RAM_SIZE) mem_.write32(portOut, 0);
                if (gdhOut && gdhOut + 4u <= RAM_SIZE)   mem_.write32(gdhOut, 0);
                setErr(-2010);
            }
            return true;
        }
        case 0x0017u: { // UpdateMovie(theMovie:4) -> OSErr(2)
            uint32_t mid = cpu_.pop32();
            if (findMovie(mid)) {
                setErr(0);
                mem_.write16(cpu_.a[7], 0);
            } else {
                setErr(-2010);
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-2010)));
            }
            return true;
        }
        case 0x0023u: { // DisposeMovie(theMovie:4)
            uint32_t mid = cpu_.pop32();
            movies_.erase(mid);
            setErr(0);
            return true;
        }
        case 0x0026u: { // GetMovieDuration(theMovie:4) -> TimeValue(4)
            uint32_t mid = cpu_.pop32();
            int32_t dur = 0;
            if (auto* mv = findMovie(mid)) { dur = mv->duration; setErr(0); }
            else setErr(-2010);
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(dur));
            return true;
        }
        case 0x0029u: { // GetMovieTimeScale(theMovie:4) -> TimeScale(4)
            uint32_t mid = cpu_.pop32();
            int32_t ts = 600;
            if (auto* mv = findMovie(mid)) { ts = mv->timeScale; setErr(0); }
            else setErr(-2010);
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(ts));
            return true;
        }
        case 0x002Bu: { // GetMovieTime(theMovie:4, currentTimePtr:4) -> TimeValue(4)
            uint32_t trPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t mid   = cpu_.pop32();
            int32_t tv = 0;
            if (auto* mv = findMovie(mid)) {
                tv = mv->timeValue;
                if (trPtr && trPtr + 16u <= RAM_SIZE) {
                    // TimeRecord: value(CompTimeValue:8), scale(4), base(4)
                    mem_.write32(trPtr + 0, 0);
                    mem_.write32(trPtr + 4, static_cast<uint32_t>(mv->timeValue));
                    mem_.write32(trPtr + 8, static_cast<uint32_t>(mv->timeScale));
                    mem_.write32(trPtr + 12, 0);
                }
                setErr(0);
            } else {
                setErr(-2010);
            }
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(tv));
            return true;
        }
        case 0x002Cu: { // SetMovieTimeValue(theMovie:4, newtime:4)
            int32_t newTime = static_cast<int32_t>(cpu_.pop32());
            uint32_t mid    = cpu_.pop32();
            if (auto* mv = findMovie(mid)) {
                mv->timeValue = std::clamp<int32_t>(newTime, 0, mv->duration);
                mv->done = (mv->timeValue >= mv->duration);
                setErr(0);
            } else {
                setErr(-2010);
            }
            return true;
        }
        case 0x002Eu: { // GetMovieTimeValue(theMovie:4) -> TimeValue(4)
            uint32_t mid = cpu_.pop32();
            int32_t tv = 0;
            if (auto* mv = findMovie(mid)) { tv = mv->timeValue; setErr(0); }
            else setErr(-2010);
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(tv));
            return true;
        }
        case 0x0037u: { // SetMovieVolume(theMovie:4, volume:2)
            int16_t vol  = static_cast<int16_t>(cpu_.pop16());
            uint32_t mid = cpu_.pop32();
            if (auto* mv = findMovie(mid)) { mv->volume = vol; setErr(0); }
            else setErr(-2010);
            return true;
        }
        case 0x0038u: { // GetMovieVolume(theMovie:4) -> int16(2)
            uint32_t mid = cpu_.pop32();
            int16_t vol = 0x0100;
            if (auto* mv = findMovie(mid)) { vol = mv->volume; setErr(0); }
            else setErr(-2010);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(vol));
            return true;
        }
        case 0x00DDu: { // IsMovieDone(theMovie:4) -> Boolean(2)
            uint32_t mid = cpu_.pop32();
            bool done = true;
            if (auto* mv = findMovie(mid)) { done = mv->done; setErr(0); }
            else setErr(-2010);
            mem_.write16(cpu_.a[7], done ? 0x0100u : 0x0000u);
            return true;
        }
        case 0x00F0u: { // NewMovieFromFile(VAR theMovie:4, resRefNum:2, VAR resId:4, resName:4, newMovieFlags:2, VAR dataRefWasChanged:4) -> OSErr(2)
            uint32_t changedPtr = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop16(); // newMovieFlags
            uint32_t namePtr    = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t resIdPtr   = cpu_.pop32() & 0x00FFFFFFu;
            int16_t  refNum     = static_cast<int16_t>(cpu_.pop16());
            uint32_t movieOut   = cpu_.pop32() & 0x00FFFFFFu;
            if (openMovieFiles_.find(refNum) == openMovieFiles_.end()) {
                if (movieOut && movieOut + 4u <= RAM_SIZE) mem_.write32(movieOut, 0);
                setErr(-43); // fnfErr
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-43)));
                return true;
            }
            HLEMovie mv;
            mv.id = nextMovieId_++;
            mv.gworld = currentPort_;
            mv.lastTaskTick = ticks_;
            uint32_t id = mv.id;
            movies_[id] = mv;
            if (movieOut && movieOut + 4u <= RAM_SIZE) mem_.write32(movieOut, id);
            if (resIdPtr && resIdPtr + 2u <= RAM_SIZE) mem_.write16(resIdPtr, 128);
            if (namePtr && namePtr < RAM_SIZE) mem_.writePString(namePtr, openMovieFiles_[refNum]);
            if (changedPtr && changedPtr < RAM_SIZE) mem_.write8(changedPtr, 0);
            setErr(0);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x00F9u: { // GetMovieBox(theMovie:4, VAR boxRect:4)
            uint32_t rectOut = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t mid     = cpu_.pop32();
            if (auto* mv = findMovie(mid)) {
                if (rectOut && rectOut + 8u <= RAM_SIZE) mem_.writeRect(rectOut, mv->box);
                setErr(0);
            } else {
                setErr(-2010);
            }
            return true;
        }
        case 0x00FAu: { // SetMovieBox(theMovie:4, boxRect:4)
            uint32_t rectPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t mid     = cpu_.pop32();
            if (auto* mv = findMovie(mid)) {
                if (rectPtr && rectPtr + 8u <= RAM_SIZE) mv->box = mem_.readRect(rectPtr);
                setErr(0);
            } else {
                setErr(-2010);
            }
            return true;
        }
        case 0x0187u: { // NewMovie(flags:4) -> Movie(4)
            cpu_.pop32(); // flags
            HLEMovie mv;
            mv.id = nextMovieId_++;
            mv.gworld = currentPort_;
            mv.lastTaskTick = ticks_;
            uint32_t id = mv.id;
            movies_[id] = mv;
            setErr(0);
            mem_.write32(cpu_.a[7], id);
            return true;
        }
        case 0x0192u: { // OpenMovieFile(fileSpec:4, VAR resRefNum:4, permission:2) -> OSErr(2)
            cpu_.pop16(); // permission
            uint32_t refOut  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t specPtr = cpu_.pop32() & 0x00FFFFFFu;
            std::string name = (specPtr && specPtr + 7u <= RAM_SIZE) ? mem_.readPString(specPtr + 6) : "Movie";
            if (name.empty()) name = "Movie";
            int16_t ref = nextMovieFileRef_++;
            openMovieFiles_[ref] = name;
            if (refOut && refOut + 2u <= RAM_SIZE) mem_.write16(refOut, static_cast<uint16_t>(ref));
            setErr(0);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0193u: { // CloseMovieFile(resRefNum:2) -> OSErr(2)
            int16_t ref = static_cast<int16_t>(cpu_.pop16());
            auto it = openMovieFiles_.find(ref);
            if (it == openMovieFiles_.end()) {
                setErr(-51);
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-51)));
                return true;
            }
            openMovieFiles_.erase(it);
            setErr(0);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x00CBu: { // ClearMoviesStickyError()
            moviesStickyErr_ = 0;
            return true;
        }
        default:
            setErr(0);
            return true;
    }
}

bool Toolbox::handleThreadDispatch() {
    // Mac OS 7.5.5 Threads Manager (_ThreadDispatch / 0xABF2)
    // D0.W = (paramWords << 8) | lowSelector
    // ThreadIDs: 0=kNoThreadID, 1=kCurrentThreadID, 2=kApplicationThreadID
    // States: 0=kReadyThreadState, 1=kStoppedThreadState, 2=kRunningThreadState
    uint16_t sel = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
    uint8_t lowSel = static_cast<uint8_t>(sel & 0xFFu);

    auto resolveTid = [&](uint32_t tid) -> uint32_t {
        return (tid == 1u) ? currentThreadId_ : tid;
    };

    switch (lowSel) {
        case 0x01u: { // CreateThreadPool(threadStyle:4, numToCreate:2, stackSize:4) -> OSErr(2) [0x0501]
            cpu_.pop32(); // stackSize
            int16_t num = static_cast<int16_t>(cpu_.pop16());
            cpu_.pop32(); // threadStyle
            if (num > 0) threadPoolCount_ += static_cast<uint32_t>(num);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x02u: { // GetFreeThreadCount(threadStyle:4, VAR freeCount:4) -> OSErr(2) [0x0402]
            uint32_t outP = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop32(); // threadStyle
            if (outP && outP + 2u <= RAM_SIZE) {
                mem_.write16(outP, static_cast<uint16_t>(std::min<uint32_t>(threadPoolCount_, 32767u)));
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x03u: { // NewThread(style:4, entry:4, param:4, stackSize:4, options:4, threadResult:4, VAR threadMade:4) -> OSErr(2) [0x0E03]
            uint32_t madeOut  = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop32(); // threadResult
            uint32_t options  = cpu_.pop32();
            uint32_t stackSz  = cpu_.pop32();
            uint32_t param    = cpu_.pop32();
            uint32_t entry    = cpu_.pop32();
            uint32_t style    = cpu_.pop32();
            MacThreadRecord rec;
            rec.id = nextThreadId_++;
            rec.style = style ? style : 1u;
            rec.entry = entry;
            rec.param = param;
            rec.stackSize = stackSz ? stackSz : 16384u;
            rec.state = (options & 1u /*kNewSuspend*/) ? 1u /*kStoppedThreadState*/ : 0u /*kReadyThreadState*/;
            uint32_t tid = rec.id;
            threads_[tid] = rec;
            if (threadPoolCount_ > 0) threadPoolCount_--;
            if (madeOut && madeOut + 4u <= RAM_SIZE) mem_.write32(madeOut, tid);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x04u: { // DisposeThread(threadToDump:4, threadResult:4, recycleThread:2) -> OSErr(2) [0x0504]
            uint16_t recycle = cpu_.pop16();
            cpu_.pop32(); // threadResult
            uint32_t tid = resolveTid(cpu_.pop32());
            if (tid == 2u) {
                // Cannot dispose the main application thread
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-617))); // threadTooManyReqsErr / bad thread
                return true;
            }
            auto it = threads_.find(tid);
            if (it == threads_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-618))); // threadNotFoundErr
                return true;
            }
            threads_.erase(it);
            if (recycle != 0) threadPoolCount_++;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x05u: { // YieldToThread(suggestedThread:4) / YieldToAnyThread(0) -> OSErr(2) [0x0205]
            uint32_t suggested = cpu_.pop32();
            if (suggested != 0u && suggested != 1u && suggested != 2u &&
                threads_.find(suggested) == threads_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-618))); // threadNotFoundErr
                return true;
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x06u: { // GetCurrentThread(VAR currentThreadID:4) -> OSErr(2) [0x0206]
            uint32_t outP = cpu_.pop32() & 0x00FFFFFFu;
            if (outP && outP + 4u <= RAM_SIZE) mem_.write32(outP, currentThreadId_);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x07u: { // GetThreadState(threadToGet:4, VAR threadState:4) -> OSErr(2) [0x0407]
            uint32_t outP = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t tid  = resolveTid(cpu_.pop32());
            auto it = threads_.find(tid);
            if (it == threads_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-618)));
                return true;
            }
            if (outP && outP + 2u <= RAM_SIZE) mem_.write16(outP, it->second.state);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x08u: { // SetThreadState(threadToSet:4, newState:2, suggestedThread:4) -> OSErr(2) [0x0508]
            cpu_.pop32(); // suggestedThread
            uint16_t newState = cpu_.pop16();
            uint32_t tid      = resolveTid(cpu_.pop32());
            auto it = threads_.find(tid);
            if (it == threads_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-618)));
                return true;
            }
            it->second.state = newState;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0Bu: { // ThreadBeginCritical() -> OSErr(2) [0x000B]
            threadCriticalDepth_++;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0Cu: { // ThreadEndCritical() -> OSErr(2) [0x000C]
            if (threadCriticalDepth_ > 0) threadCriticalDepth_--;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x12u: { // SetThreadStateEndCritical(threadToSet:4, newState:2, suggestedThread:4) -> OSErr(2) [0x0512]
            cpu_.pop32(); // suggestedThread
            uint16_t newState = cpu_.pop16();
            uint32_t tid      = resolveTid(cpu_.pop32());
            if (threadCriticalDepth_ > 0) threadCriticalDepth_--;
            auto it = threads_.find(tid);
            if (it == threads_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-618)));
                return true;
            }
            it->second.state = newState;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x13u: { // GetDefaultThreadStackSize(threadStyle:4, VAR stackSize:4) -> OSErr(2) [0x0413]
            uint32_t outP = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop32(); // threadStyle
            if (outP && outP + 4u <= RAM_SIZE) mem_.write32(outP, 16384u);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x14u: { // ThreadCurrentStackSpace(thread:4, VAR freeStack:4) -> OSErr(2) [0x0414]
            uint32_t outP = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t tid  = resolveTid(cpu_.pop32());
            auto it = threads_.find(tid);
            if (it == threads_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-618)));
                return true;
            }
            if (outP && outP + 4u <= RAM_SIZE) mem_.write32(outP, it->second.stackSize);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        default: {
            uint32_t paramWords = (sel >> 8) & 0xFFu;
            cpu_.a[7] += paramWords * 2u;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
    }
}

bool Toolbox::handleQDExtensions() {
    // _QDExtensions (0xAB1D): Offscreen GWorld Manager supporting 1/2/4/8/16/32-bit depths
    uint16_t paramBytes = static_cast<uint16_t>((cpu_.d[0] >> 16) & 0xFFFFu);
    uint16_t sel = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);

    auto validDepth = [](int16_t d) -> bool {
        return d == 1 || d == 2 || d == 4 || d == 8 || d == 16 || d == 32;
    };
    auto computeRowBytes = [](int width, int bpp) -> uint32_t {
        uint64_t bits = static_cast<uint64_t>(std::max(1, width)) * static_cast<uint64_t>(bpp);
        return static_cast<uint32_t>(((bits + 31u) / 32u) * 4u);
    };
    auto configurePixMap = [&](uint32_t pmH, uint32_t pixBuf, uint32_t rowBytes,
                               const MacRect& bounds, int16_t bpp, uint32_t cTabH) {
        uint32_t pm = pmH ? mem_.derefHandle(pmH) : 0;
        if (!pm) return;
        mem_.write32(pm + 0, pixBuf);
        mem_.write16(pm + 4, static_cast<uint16_t>(0x8000u | (rowBytes & 0x3FFFu)));
        mem_.writeRect(pm + 6, bounds);
        mem_.write16(pm + 14, 4u); // pmVersion = 4 (32-bit clean baseAddr)
        mem_.write16(pm + 16, 0u); // packType
        mem_.write32(pm + 18, 0u); // packSize
        mem_.write32(pm + 22, 0x00480000u); // hRes = 72 dpi
        mem_.write32(pm + 26, 0x00480000u); // vRes = 72 dpi
        mem_.write16(pm + 30, (bpp >= 16) ? 16u : 0u); // pixelType: 16=RGBDirect, 0=chunky
        mem_.write16(pm + 32, static_cast<uint16_t>(bpp));
        mem_.write16(pm + 34, (bpp >= 16) ? 3u : 1u); // cmpCount
        mem_.write16(pm + 36, static_cast<uint16_t>(bpp == 16 ? 5 : (bpp == 32 ? 8 : bpp))); // cmpSize
        mem_.write32(pm + 38, 0u); // planeBytes
        if (cTabH) {
            mem_.write32(pm + 42, cTabH);
        } else if (bpp <= 8) {
            uint32_t ct = colorQD_.getCTable(bpp);
            mem_.write32(pm + 42, ct ? ct : colorQD_.mainClut());
        } else {
            // Direct 16/32-bit PixMap uses minimal dummy CTabHandle
            if (mem_.read32(pm + 42) == 0) {
                uint32_t dummyCt = mem_.newHandle(8, true);
                mem_.write32(pm + 42, dummyCt);
            }
        }
    };
    auto createOffscreenGWorld = [&](int16_t depthReq, const MacRect& bounds,
                                     uint32_t cTabH, uint32_t aGDevice, uint32_t flags,
                                     uint32_t& outGw) -> int16_t {
        int16_t bpp = depthReq;
        if (bpp == 0) {
            uint32_t refGd = aGDevice ? aGDevice : colorQD_.mainGDevice();
            uint32_t gd = refGd ? mem_.derefHandle(refGd) : 0;
            uint32_t pmH = gd ? mem_.read32(gd + 22) : 0;
            uint32_t pm = pmH ? mem_.derefHandle(pmH) : 0;
            int16_t gdDepth = pm ? static_cast<int16_t>(mem_.read16(pm + 32)) : 0;
            bpp = validDepth(gdDepth) ? gdDepth : (qd_.colorMode() ? 8 : 1);
        }
        if (!validDepth(bpp)) return -150; // cDepthErr
        int w = std::max(1, bounds.width());
        int h = std::max(1, bounds.height());
        uint32_t rowBytes = computeRowBytes(w, bpp);
        if (rowBytes > 0x3FFCu) return -147; // cTempMemErr / rowBytes overflow
        uint32_t bufSize = rowBytes * static_cast<uint32_t>(h);
        uint32_t pixBuf = mem_.newPtr(bufSize, true);
        if (!pixBuf) return -108; // memFullErr
        uint32_t pmH = colorQD_.newPixMap();
        if (!pmH) {
            mem_.disposePtr(pixBuf);
            return -108;
        }
        configurePixMap(pmH, pixBuf, rowBytes, bounds, bpp, cTabH);
        uint32_t gw = mem_.newPtr(108, true);
        if (!gw) {
            colorQD_.disposePixMap(pmH);
            mem_.disposePtr(pixBuf);
            return -108;
        }
        colorQD_.initCGrafPort(gw, bounds, bounds, pmH);

        uint32_t gdH = 0;
        bool ownsGd = false;
        if ((flags & 0x00000002u /*noNewDevice*/) && aGDevice) {
            gdH = aGDevice & 0x00FFFFFFu;
        } else {
            gdH = mem_.newHandle(62, true);
            if (gdH) {
                ownsGd = true;
                if (uint32_t gd = mem_.derefHandle(gdH)) {
                    mem_.write16(gd + 4, (bpp >= 16) ? 2u /*directType*/ : 0u /*clutType*/);
                    mem_.write16(gd + 10, 4u);
                    mem_.write16(gd + 20, (bpp > 1) ? 0x0001u : 0x0000u); // gdFlags: color
                    mem_.write32(gd + 22, pmH);
                    mem_.writeRect(gd + 34, bounds);
                }
            } else {
                gdH = colorQD_.mainGDevice();
            }
        }
        HLEGWorld rec;
        rec.gwPtr = gw & 0x00FFFFFFu;
        rec.pmHandle = pmH & 0x00FFFFFFu;
        rec.gdHandle = gdH & 0x00FFFFFFu;
        rec.ownsGDevice = ownsGd;
        rec.pixBuf = pixBuf & 0x00FFFFFFu;
        rec.pixelDepth = bpp;
        rec.rowBytes = rowBytes;
        rec.bounds = bounds;
        gworlds_[rec.gwPtr] = rec;
        pixMapStates_[rec.pmHandle] = (flags & 0x00000001u /*pixPurge*/) ? 0x00000040u : 0x00000000u;
        outGw = gw;
        return 0;
    };

    switch (sel) {
        case 0x0000u: { // NewGWorld(VAR offscreenGWorld, pixelDepth, boundsRect, cTable, aGDevice, flags) -> QDErr
            uint32_t flags   = cpu_.pop32();
            uint32_t aGDev   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t cTabH   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t rectPtr = cpu_.pop32() & 0x00FFFFFFu;
            int16_t  depth   = static_cast<int16_t>(cpu_.pop16());
            uint32_t gwOut   = cpu_.pop32() & 0x00FFFFFFu;
            MacRect bounds = (rectPtr && rectPtr + 8u <= RAM_SIZE) ? mem_.readRect(rectPtr) : MacRect{0, 0, 342, 512};
            uint32_t gw = 0;
            int16_t err = createOffscreenGWorld(depth, bounds, cTabH, aGDev, flags, gw);
            if (gwOut && gwOut + 4u <= RAM_SIZE) mem_.write32(gwOut, gw);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
            return true;
        }
        case 0x0001u: { // LockPixels(pm:4) -> Boolean(2)
            uint32_t pmH = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t pm = pmH ? mem_.derefHandle(pmH) : 0;
            bool ok = (pm && mem_.read32(pm) != 0);
            if (ok) pixMapStates_[pmH] |= 0x00000080u; // pixelsLocked
            mem_.write16(cpu_.a[7], ok ? 0x0100u : 0x0000u);
            return true;
        }
        case 0x0002u: { // UnlockPixels(pm:4)
            uint32_t pmH = cpu_.pop32() & 0x00FFFFFFu;
            if (pmH) pixMapStates_[pmH] &= ~0x00000080u;
            return true;
        }
        case 0x0003u: { // UpdateGWorld(VAR offscreenGWorld, pixelDepth, boundsRect, cTable, aGDevice, flags) -> GWorldFlags(4)
            uint32_t flags   = cpu_.pop32();
            uint32_t aGDev   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t cTabH   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t rectPtr = cpu_.pop32() & 0x00FFFFFFu;
            int16_t  depth   = static_cast<int16_t>(cpu_.pop16());
            uint32_t gwPtrP  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t gw = (gwPtrP && gwPtrP + 4u <= RAM_SIZE) ? (mem_.read32(gwPtrP) & 0x00FFFFFFu) : 0u;
            auto it = gworlds_.find(gw);
            if (it == gworlds_.end()) {
                MacRect bounds = (rectPtr && rectPtr + 8u <= RAM_SIZE) ? mem_.readRect(rectPtr) : MacRect{0, 0, 342, 512};
                uint32_t newGw = 0;
                int16_t err = createOffscreenGWorld(depth, bounds, cTabH, aGDev, flags, newGw);
                if (err != 0) {
                    mem_.write32(cpu_.a[7], 0x80000000u | static_cast<uint16_t>(err));
                } else {
                    if (gwPtrP && gwPtrP + 4u <= RAM_SIZE) mem_.write32(gwPtrP, newGw);
                    mem_.write32(cpu_.a[7], (1u << 17) | (1u << 19) | (1u << 20)); // newDepth|newRowBytes|reallocPix
                }
                return true;
            }
            HLEGWorld& rec = it->second;
            int16_t newBpp = (depth > 0) ? depth : rec.pixelDepth;
            if (!validDepth(newBpp)) {
                mem_.write32(cpu_.a[7], 0x80000000u | static_cast<uint16_t>(static_cast<int16_t>(-150)));
                return true;
            }
            MacRect newBounds = (rectPtr && rectPtr + 8u <= RAM_SIZE) ? mem_.readRect(rectPtr) : rec.bounds;
            int newW = std::max(1, newBounds.width());
            int newH = std::max(1, newBounds.height());
            uint32_t newRB = computeRowBytes(newW, newBpp);
            if (newRB > 0x3FFCu) {
                mem_.write32(cpu_.a[7], 0x80000000u | static_cast<uint16_t>(static_cast<int16_t>(-147)));
                return true;
            }
            uint32_t resFlags = 0;
            bool depthChanged = (newBpp != rec.pixelDepth);
            bool rbChanged = (newRB != rec.rowBytes);
            bool sizeChanged = (newBounds.width() != rec.bounds.width() || newBounds.height() != rec.bounds.height() ||
                                newBounds.top != rec.bounds.top || newBounds.left != rec.bounds.left);
            if (depthChanged) resFlags |= (1u << 17); // newDepth
            if (rbChanged)    resFlags |= (1u << 19); // newRowBytes
            if (cTabH != 0)   resFlags |= (1u << 16); // mapPix

            if (depthChanged || rbChanged || sizeChanged) {
                uint32_t newBuf = mem_.newPtr(newRB * static_cast<uint32_t>(newH), true);
                if (!newBuf) {
                    mem_.write32(cpu_.a[7], 0x80000000u | static_cast<uint16_t>(static_cast<int16_t>(-108)));
                    return true;
                }
                if ((flags & (1u << 28) /*clipPix*/) && !depthChanged && rec.pixBuf) {
                    int copyH = std::min(std::max(1, rec.bounds.height()), newH);
                    uint32_t copyBytes = std::min(rec.rowBytes, newRB);
                    for (int row = 0; row < copyH; ++row) {
                        mem_.blockMove(rec.pixBuf + static_cast<uint32_t>(row) * rec.rowBytes,
                                       newBuf + static_cast<uint32_t>(row) * newRB, copyBytes);
                    }
                }
                if (rec.pixBuf) mem_.disposePtr(rec.pixBuf);
                rec.pixBuf = newBuf & 0x00FFFFFFu;
                rec.pixelDepth = newBpp;
                rec.rowBytes = newRB;
                rec.bounds = newBounds;
                resFlags |= (1u << 20); // reallocPix
            }
            configurePixMap(rec.pmHandle, rec.pixBuf, rec.rowBytes, rec.bounds, rec.pixelDepth, cTabH);
            mem_.writeRect(rec.gwPtr + 16, rec.bounds); // CGrafPort.portRect
            if (uint32_t vis = mem_.read32(rec.gwPtr + 24)) setRegionRect(vis, rec.bounds);
            if (uint32_t clp = mem_.read32(rec.gwPtr + 28)) setRegionRect(clp, rec.bounds);
            if (rec.ownsGDevice && rec.gdHandle) {
                if (uint32_t gd = mem_.derefHandle(rec.gdHandle)) {
                    mem_.write16(gd + 4, (rec.pixelDepth >= 16) ? 2u : 0u);
                    mem_.write16(gd + 20, (rec.pixelDepth > 1) ? 0x0001u : 0x0000u);
                    mem_.writeRect(gd + 34, rec.bounds);
                }
            }
            if ((currentPort_ & 0x00FFFFFFu) == rec.gwPtr) {
                syncQuickDrawFromPort(currentPort_);
            }
            mem_.write32(cpu_.a[7], resFlags);
            return true;
        }
        case 0x0004u: { // DisposeGWorld(offscreenGWorld:4)
            uint32_t gw = cpu_.pop32() & 0x00FFFFFFu;
            if (gw) {
                if (auto it = gworlds_.find(gw); it != gworlds_.end()) {
                    if (it->second.pixBuf) mem_.disposePtr(it->second.pixBuf);
                    pixMapStates_.erase(it->second.pmHandle);
                    if (it->second.ownsGDevice && it->second.gdHandle) {
                        colorQD_.disposeGDevice(it->second.gdHandle);
                    }
                    gworlds_.erase(it);
                }
                if ((currentPort_ & 0x00FFFFFFu) == gw) {
                    currentPort_ = screenPort_;
                    if (qdGlobalsPtr_) mem_.write32(qdGlobalsPtr_, currentPort_);
                    if (currentPort_) syncQuickDrawFromPort(currentPort_);
                }
                colorQD_.closeCGrafPort(gw);
                mem_.disposePtr(gw);
            }
            return true;
        }
        case 0x0005u: { // GetGWorld(VAR port:4, VAR gdh:4)
            uint32_t gdhOut  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t portOut = cpu_.pop32() & 0x00FFFFFFu;
            if (portOut && portOut + 4u <= RAM_SIZE) mem_.write32(portOut, currentPort_);
            if (gdhOut && gdhOut + 4u <= RAM_SIZE)   mem_.write32(gdhOut, colorQD_.currentGDevice());
            return true;
        }
        case 0x0006u: { // SetGWorld(port:4, gdh:4)
            uint32_t gdh  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t port = cpu_.pop32() & 0x00FFFFFFu;
            if (!gdh && port) {
                if (auto it = gworlds_.find(port); it != gworlds_.end() && it->second.gdHandle) {
                    gdh = it->second.gdHandle;
                }
            }
            if (gdh) {
                colorQD_.setGDevice(gdh);
                mem_.write32(0x08A4, colorQD_.currentGDevice());
            }
            if (port) {
                currentPort_ = port;
                if (qdGlobalsPtr_) mem_.write32(qdGlobalsPtr_, currentPort_);
                syncQuickDrawFromPort(currentPort_);
            }
            return true;
        }
        case 0x0007u: // CTabChanged(ctab:4)
        case 0x0008u: // PixPatChanged(ppat:4)
        case 0x0009u: // PortChanged(port:4)
        case 0x000Au: { // GDeviceChanged(gdh:4)
            cpu_.pop32();
            return true;
        }
        case 0x000Bu: { // AllowPurgePixels(pm:4)
            uint32_t pmH = cpu_.pop32() & 0x00FFFFFFu;
            if (pmH) pixMapStates_[pmH] |= 0x00000040u; // pixelsPurgeable
            return true;
        }
        case 0x000Cu: { // NoPurgePixels(pm:4)
            uint32_t pmH = cpu_.pop32() & 0x00FFFFFFu;
            if (pmH) pixMapStates_[pmH] &= ~0x00000040u;
            return true;
        }
        case 0x000Du: { // GetPixelsState(pm:4) -> GWorldFlags(4)
            uint32_t pmH = cpu_.pop32() & 0x00FFFFFFu;
            auto it = pixMapStates_.find(pmH);
            uint32_t state = (it != pixMapStates_.end()) ? it->second : 0x00000080u;
            mem_.write32(cpu_.a[7], state);
            return true;
        }
        case 0x000Eu: { // SetPixelsState(pm:4, state:4)
            uint32_t state = cpu_.pop32();
            uint32_t pmH   = cpu_.pop32() & 0x00FFFFFFu;
            if (pmH) pixMapStates_[pmH] = state & (0x00000040u | 0x00000080u | 0x00000008u);
            return true;
        }
        case 0x000Fu: { // GetPixBaseAddr(pm:4) -> Ptr(4)
            uint32_t pmH = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t pm = pmH ? mem_.derefHandle(pmH) : 0;
            uint32_t base = pm ? mem_.read32(pm) : 0;
            mem_.write32(cpu_.a[7], base);
            return true;
        }
        case 0x0012u: { // GetGWorldDevice(offscreenGWorld:4) -> GDHandle(4)
            uint32_t gw = cpu_.pop32() & 0x00FFFFFFu;
            auto it = gworlds_.find(gw);
            uint32_t gdH = (it != gworlds_.end() && it->second.gdHandle) ? it->second.gdHandle : colorQD_.mainGDevice();
            mem_.write32(cpu_.a[7], gdH);
            return true;
        }
        case 0x0013u: { // QDDone(port:4) -> Boolean(2)
            cpu_.pop32();
            mem_.write16(cpu_.a[7], 0x0100u);
            return true;
        }
        case 0x0014u: { // OffscreenVersion() -> long(4)
            mem_.write32(cpu_.a[7], 0x00000130u);
            return true;
        }
        case 0x0016u: { // PixMap32Bit(pmHandle:4) -> Boolean(2)
            uint32_t pmH = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t pm = pmH ? mem_.derefHandle(pmH) : 0;
            bool is32 = pm && (mem_.read16(pm + 14) == 4u || mem_.read16(pm + 32) == 32u);
            mem_.write16(cpu_.a[7], is32 ? 0x0100u : 0x0000u);
            return true;
        }
        case 0x0017u: { // GetGWorldPixMap(offscreenGWorld:4) -> PixMapHandle(4)
            uint32_t gw = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t pmH = 0;
            if (auto it = gworlds_.find(gw); it != gworlds_.end()) {
                pmH = it->second.pmHandle;
            } else if (gw && colorQD_.isColorPort(gw)) {
                pmH = mem_.read32(gw + 2);
            } else {
                pmH = colorQD_.mainPixMap();
            }
            mem_.write32(cpu_.a[7], pmH);
            return true;
        }
        case 0x0018u: { // GetPixRowBytes(pm:4) -> long(4)
            uint32_t pmH = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t pm = pmH ? mem_.derefHandle(pmH) : 0;
            uint32_t rb = pm ? static_cast<uint32_t>(mem_.read16(pm + 4) & 0x3FFFu) : 0u;
            mem_.write32(cpu_.a[7], rb);
            return true;
        }
        default: {
            cpu_.a[7] += paramBytes;
            return true;
        }
    }
}

bool Toolbox::handleTSMDispatch() {
    // Mac OS 7.5.5 Text Services Manager (_TSMDispatch / 0xAA54)
    // Selector in D0.W (from Universal Interfaces TextServices.h)
    uint16_t sel = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
    constexpr int16_t tsmInvalidDocIDErr = -2505;

    switch (sel) {
        case 0x0000u: { // NewTSMDocument(numOfInterface:2, supportedTypes:4, VAR idocID:4, refcon:4) -> OSErr(2)
            uint32_t refCon  = cpu_.pop32();
            uint32_t docOut  = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop32(); // supportedInterfaceTypes
            cpu_.pop16(); // numOfInterface
            if (!docOut || docOut + 4u > RAM_SIZE) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-50))); // paramErr
                return true;
            }
            TSMDocumentRecord rec;
            rec.id = nextTsmDocId_++;
            rec.active = false;
            rec.useInputWindow = false;
            rec.refCon = refCon;
            uint32_t id = rec.id;
            tsmDocs_[id] = rec;
            mem_.write32(docOut, id);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0001u: { // DeleteTSMDocument(idocID:4) -> OSErr(2)
            uint32_t id = cpu_.pop32();
            auto it = tsmDocs_.find(id);
            if (it == tsmDocs_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(tsmInvalidDocIDErr));
                return true;
            }
            if (activeTsmDocId_ == id) activeTsmDocId_ = 0;
            tsmDocs_.erase(it);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0002u: { // ActivateTSMDocument(idocID:4) -> OSErr(2)
            uint32_t id = cpu_.pop32();
            auto it = tsmDocs_.find(id);
            if (it == tsmDocs_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(tsmInvalidDocIDErr));
                return true;
            }
            if (activeTsmDocId_ && activeTsmDocId_ != id) {
                if (auto prev = tsmDocs_.find(activeTsmDocId_); prev != tsmDocs_.end()) prev->second.active = false;
            }
            it->second.active = true;
            activeTsmDocId_ = id;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0003u: { // DeactivateTSMDocument(idocID:4) -> OSErr(2)
            uint32_t id = cpu_.pop32();
            auto it = tsmDocs_.find(id);
            if (it == tsmDocs_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(tsmInvalidDocIDErr));
                return true;
            }
            it->second.active = false;
            if (activeTsmDocId_ == id) activeTsmDocId_ = 0;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0004u: { // TSMEvent(event:4) -> Boolean(2)
            cpu_.pop32();
            mem_.write16(cpu_.a[7], 0x0000u); // false: not consumed by an IME
            return true;
        }
        case 0x0005u: { // TSMMenuSelect(menuResult:4) -> Boolean(2)
            cpu_.pop32();
            mem_.write16(cpu_.a[7], 0x0000u);
            return true;
        }
        case 0x0006u: { // SetTSMCursor(mousePos:4) -> Boolean(2)
            cpu_.pop32();
            mem_.write16(cpu_.a[7], 0x0000u);
            return true;
        }
        case 0x0007u: { // FixTSMDocument(idocID:4) -> OSErr(2)
            uint32_t id = cpu_.pop32();
            int16_t err = (tsmDocs_.find(id) != tsmDocs_.end()) ? 0 : tsmInvalidDocIDErr;
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
            return true;
        }
        case 0x0008u: { // GetServiceList(num:2, types:4, VAR list:4, VAR seed:4) -> OSErr(2)
            uint32_t seedOut = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t listOut = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop32(); // types
            cpu_.pop16(); // num
            if (listOut && listOut + 4u <= RAM_SIZE) {
                uint32_t h = mem_.newHandle(2, true);
                mem_.write32(listOut, h);
            }
            if (seedOut && seedOut + 4u <= RAM_SIZE) mem_.write32(seedOut, 1u);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0009u: { // OpenTextService(idocID:4, comp:4, VAR inst:4) -> OSErr(2)
            uint32_t instOut = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop32();
            cpu_.pop32();
            if (instOut && instOut + 4u <= RAM_SIZE) mem_.write32(instOut, 0);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-2508))); // tsmCantOpenComponentErr
            return true;
        }
        case 0x000Au: { // CloseTextService(idocID:4, inst:4) -> OSErr(2)
            cpu_.pop32(); cpu_.pop32();
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x000Eu: { // SetTextServiceLanguage(slPtr:4) -> OSErr(2)
            uint32_t p = cpu_.pop32() & 0x00FFFFFFu;
            if (p && p + 4u <= RAM_SIZE) {
                tsmScript_ = static_cast<int16_t>(mem_.read16(p + 0));
                tsmLang_   = static_cast<int16_t>(mem_.read16(p + 2));
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x000Fu: { // GetTextServiceLanguage(slPtr:4) -> OSErr(2)
            uint32_t p = cpu_.pop32() & 0x00FFFFFFu;
            if (p && p + 4u <= RAM_SIZE) {
                mem_.write16(p + 0, static_cast<uint16_t>(tsmScript_));
                mem_.write16(p + 2, static_cast<uint16_t>(tsmLang_));
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0010u: { // UseInputWindow(idocID:4, useWindow:2) -> OSErr(2)
            bool useWin = (cpu_.pop16() != 0);
            uint32_t id = cpu_.pop32();
            if (id != 0) {
                auto it = tsmDocs_.find(id);
                if (it == tsmDocs_.end()) {
                    mem_.write16(cpu_.a[7], static_cast<uint16_t>(tsmInvalidDocIDErr));
                    return true;
                }
                it->second.useInputWindow = useWin;
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0014u: { // InitTSMAwareApplication() -> OSErr(2)
            tsmAwareApp_ = true;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x0015u: { // CloseTSMAwareApplication() -> OSErr(2)
            tsmAwareApp_ = false;
            tsmDocs_.clear();
            activeTsmDocId_ = 0;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        default: {
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
    }
}

bool Toolbox::handleSlotManager() {
    // Mac OS 7.5.5 Slot Manager (_SlotManager / 0xA06E, A0 = SpBlockPtr, D0.W = selector)
    // Exposes ClassicMac's built-in display card in Slot 0x09, sRsrcID 0x80 (catDisplay=3, typeVideo=1, refNum=-49).
    uint32_t sp = cpu_.a[0] & 0x00FFFFFFu;
    uint16_t sel = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
    constexpr int16_t smEmptySlot    = -300;
    constexpr int16_t smNoMoresRsrcs = -344;
    constexpr uint8_t kVideoSlot     = 0x09u;
    constexpr uint8_t kVideoRsrcID   = 0x80u;
    constexpr uint16_t kCatDisplay   = 0x0003u;
    constexpr uint16_t kTypeVideo    = 0x0001u;
    constexpr uint16_t kDrSwApple    = 0x0001u;
    constexpr uint16_t kDrHwTFB      = 0x0001u;

    if (!slotVideoRsrcPtr_) {
        slotVideoRsrcPtr_ = mem_.newPtr(64, true);
        if (slotVideoRsrcPtr_) {
            // Minimal VPBlock-compatible data at slotVideoRsrcPtr_
            mem_.write32(slotVideoRsrcPtr_ + 0, 0); // vpBaseOffset
            mem_.write16(slotVideoRsrcPtr_ + 4, static_cast<uint16_t>(mem_.screenWidth()));
            mem_.writeRect(slotVideoRsrcPtr_ + 6, {0, 0, static_cast<int16_t>(mem_.screenHeight()),
                                                   static_cast<int16_t>(mem_.screenWidth())});
            mem_.write16(slotVideoRsrcPtr_ + 22, 0); // vpPixelType
            mem_.write16(slotVideoRsrcPtr_ + 24, qd_.colorMode() ? 8u : 1u);
        }
    }

    auto fillVideoSRsrc = [&](uint32_t blk) {
        mem_.write32(blk + 4, slotVideoRsrcPtr_);                // spsPointer
        mem_.write16(blk + 36, 0);                               // spIOReserved
        mem_.write16(blk + 38, static_cast<uint16_t>(static_cast<int16_t>(-49))); // spRefNum (.Display_Video)
        mem_.write16(blk + 40, kCatDisplay);                     // spCategory
        mem_.write16(blk + 42, kTypeVideo);                      // spCType
        mem_.write16(blk + 44, kDrSwApple);                      // spDrvrSW
        mem_.write16(blk + 46, kDrHwTFB);                        // spDrvrHW
        mem_.write8(blk + 49, kVideoSlot);                       // spSlot
        mem_.write8(blk + 50, kVideoRsrcID);                     // spID
        mem_.write8(blk + 51, 0);                                // spExtDev
        mem_.write8(blk + 52, 0);                                // spHwDev
        mem_.write8(blk + 53, 0x0Fu);                            // spByteLanes
        mem_.write8(blk + 54, 0);                                // spFlags
    };

    auto typeMatches = [&](uint32_t blk) -> bool {
        uint8_t mask = mem_.read8(blk + 48); // spTBMask: bit 3=ignore cat, 2=ignore cType, 1=ignore drvrSW, 0=ignore drvrHW
        if ((mask & 0x08u) == 0 && mem_.read16(blk + 40) != kCatDisplay) return false;
        if ((mask & 0x04u) == 0 && mem_.read16(blk + 42) != kTypeVideo)  return false;
        if ((mask & 0x02u) == 0 && mem_.read16(blk + 44) != kDrSwApple)  return false;
        if ((mask & 0x01u) == 0 && mem_.read16(blk + 46) != kDrHwTFB)    return false;
        return true;
    };

    int16_t err = 0;
    if (!sp || sp + 56u > RAM_SIZE) {
        err = -50; // paramErr
    } else {
        switch (sel) {
            case 0x0005u: { // SGetBlock
                uint32_t sz = mem_.read32(sp + 8);
                if (sz == 0 || sz > 65536u) sz = 44u; // default VPBlock size
                uint32_t blk = mem_.newPtr(sz, true);
                if (blk && sz >= 32u) {
                    mem_.write32(blk + 0, 0);
                    mem_.write16(blk + 4, static_cast<uint16_t>(mem_.screenWidth()));
                    mem_.writeRect(blk + 6, {0, 0, static_cast<int16_t>(mem_.screenHeight()),
                                             static_cast<int16_t>(mem_.screenWidth())});
                }
                mem_.write32(sp + 0, blk); // spResult
                mem_.write32(sp + 8, blk ? sz : 0u);
                err = blk ? 0 : -108;
                break;
            }
            case 0x0006u: { // SFindStruct
                mem_.write32(sp + 4, slotVideoRsrcPtr_); // spsPointer
                err = 0;
                break;
            }
            case 0x0008u: { // SVersion
                mem_.write32(sp + 0, 0x00000002u); // Slot Manager v2 (32-bit clean Mac OS 7.5.5)
                mem_.write32(sp + 4, 0u);
                err = 0;
                break;
            }
            case 0x000Bu: { // SGetSRsrc
                uint32_t pdata = mem_.read32(sp + 24);
                bool wantNext = (pdata & 0x00000001u) != 0; // fNext
                bool oneSlot  = (pdata & 0x00000004u) != 0; // fOneSlot
                uint8_t curSlot = mem_.read8(sp + 49);
                uint8_t curID   = mem_.read8(sp + 50);
                bool hit = false;
                if (wantNext) {
                    if (oneSlot) hit = (curSlot == kVideoSlot && curID < kVideoRsrcID);
                    else hit = (curSlot < kVideoSlot) || (curSlot == kVideoSlot && curID < kVideoRsrcID);
                } else {
                    hit = (curSlot == kVideoSlot && curID == kVideoRsrcID);
                }
                if (hit) { fillVideoSRsrc(sp); err = 0; }
                else     { err = smNoMoresRsrcs; }
                break;
            }
            case 0x000Cu: { // SGetTypeSRsrc
                uint32_t pdata = mem_.read32(sp + 24);
                bool wantNext = (pdata & 0x00000001u) != 0;
                uint8_t curSlot = mem_.read8(sp + 49);
                uint8_t curID   = mem_.read8(sp + 50);
                bool posOk = wantNext
                    ? ((curSlot < kVideoSlot) || (curSlot == kVideoSlot && curID < kVideoRsrcID))
                    : (curSlot == kVideoSlot && curID == kVideoRsrcID);
                if (posOk && typeMatches(sp)) { fillVideoSRsrc(sp); err = 0; }
                else                          { err = smNoMoresRsrcs; }
                break;
            }
            case 0x0010u: { // SReadInfo(spBlk: spResult -> caller's SInfoRecPtr)
                uint8_t slot = mem_.read8(sp + 49);
                uint32_t dst = mem_.read32(sp + 0) & 0x00FFFFFFu;
                if (slot != kVideoSlot && slot != 0u) {
                    err = smEmptySlot;
                } else {
                    if (dst && dst + 24u <= RAM_SIZE) {
                        mem_.zeroBytes(dst, 24);
                        mem_.write32(dst + 0, slotVideoRsrcPtr_); // siDirPtr
                        mem_.write16(dst + 4, 0);                 // siInitStatusA
                        mem_.write16(dst + 6, 0);                 // siInitStatusV
                        mem_.write8(dst + 8, 1);                  // siState = initialized
                        mem_.write8(dst + 9, 0x0Fu);              // siCPUByteLanes
                        mem_.write32(dst + 16, slotVideoRsrcPtr_); // siROMAddr
                        mem_.write8(dst + 20, kVideoSlot);        // siSlot
                    }
                    err = 0;
                }
                break;
            }
            case 0x0011u: { // SReadPRAMRec(spBlk: spResult -> caller's SPRAMRecord 8B)
                uint8_t slot = mem_.read8(sp + 49);
                uint32_t dst = mem_.read32(sp + 0) & 0x00FFFFFFu;
                if (slot != kVideoSlot && slot != 0u) {
                    err = smEmptySlot;
                } else {
                    if (dst && dst + 8u <= RAM_SIZE) {
                        mem_.zeroBytes(dst, 8);
                        mem_.write16(dst + 0, 0x0001u); // boardID
                    }
                    err = 0;
                }
                break;
            }
            case 0x0014u: { // SNextSRsrc
                uint8_t curSlot = mem_.read8(sp + 49);
                uint8_t curID   = mem_.read8(sp + 50);
                if (curSlot < kVideoSlot || (curSlot == kVideoSlot && curID < kVideoRsrcID)) {
                    fillVideoSRsrc(sp);
                    err = 0;
                } else {
                    err = smNoMoresRsrcs;
                }
                break;
            }
            case 0x0015u: { // SNextTypeSRsrc
                uint8_t curSlot = mem_.read8(sp + 49);
                uint8_t curID   = mem_.read8(sp + 50);
                if ((curSlot < kVideoSlot || (curSlot == kVideoSlot && curID < kVideoRsrcID)) && typeMatches(sp)) {
                    fillVideoSRsrc(sp);
                    err = 0;
                } else {
                    err = smNoMoresRsrcs;
                }
                break;
            }
            case 0x0016u: { // SRsrcInfo
                uint8_t slot = mem_.read8(sp + 49);
                uint8_t id   = mem_.read8(sp + 50);
                if (slot == kVideoSlot && (id == kVideoRsrcID || id == 0)) {
                    fillVideoSRsrc(sp);
                    err = 0;
                } else {
                    err = smNoMoresRsrcs;
                }
                break;
            }
            case 0x0019u: { // SReadDrvrName(spBlk: spResult -> caller's Str255 buffer)
                uint8_t slot = mem_.read8(sp + 49);
                uint32_t dst = mem_.read32(sp + 0) & 0x00FFFFFFu;
                if (slot != kVideoSlot && slot != 0u) {
                    err = smNoMoresRsrcs;
                } else {
                    if (dst && dst + 16u <= RAM_SIZE) mem_.writePString(dst, ".Display_Video");
                    err = 0;
                }
                break;
            }
            case 0x001Bu:   // SFindDevBase
            case 0x001Cu: { // SFindBigDevBase
                mem_.write32(sp + 0, mem_.screenBase());
                err = 0;
                break;
            }
            default:
                err = 0;
                break;
        }
    }
    cpu_.d[0] = static_cast<uint32_t>(static_cast<int32_t>(err));
    cpu_.setNZ(cpu_.d[0], 2);
    return true;
}

bool Toolbox::handlePictUtilDispatch() {
    // Mac OS 7.5.5 Picture Utilities Package (_PictUtilDispatch / 0xA831)
    // D0.W = (paramWords << 8) | lowSelector (from Universal Interfaces PictUtils.h)
    uint16_t sel = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
    uint8_t lowSel = static_cast<uint8_t>(sel & 0xFFu);
    constexpr int16_t pictInfoIDError = -11000;

    auto addUniqueColor = [](std::vector<MacRGB16>& pal, MacRGB16 c, bool suppressBW) {
        if (suppressBW) {
            bool isBlk = (c.r == 0 && c.g == 0 && c.b == 0);
            bool isWht = (c.r == 0xFFFFu && c.g == 0xFFFFu && c.b == 0xFFFFu);
            if (isBlk || isWht) return;
        }
        for (const auto& e : pal) {
            if (e.r == c.r && e.g == c.g && e.b == c.b) return;
        }
        if (pal.size() < 256u) pal.push_back(c);
    };

    auto unionRect = [](PictInfoSession& s, const MacRect& r) {
        if (!s.hasRect) {
            s.bounds = r;
            s.hasRect = true;
        } else {
            s.bounds.top    = std::min(s.bounds.top, r.top);
            s.bounds.left   = std::min(s.bounds.left, r.left);
            s.bounds.bottom = std::max(s.bounds.bottom, r.bottom);
            s.bounds.right  = std::max(s.bounds.right, r.right);
        }
    };

    auto analyzePixMap = [&](PictInfoSession& s, uint32_t pmH) -> bool {
        pmH &= 0x00FFFFFFu;
        uint32_t pm = pmH ? (mem_.derefHandle(pmH) & 0x00FFFFFFu) : 0u;
        if (!pm || pm + 50u > RAM_SIZE) return false;
        uint32_t base = mem_.read32(pm + 0) & 0x00FFFFFFu;
        uint16_t rbRaw = mem_.read16(pm + 4);
        uint32_t rowBytes = static_cast<uint32_t>(rbRaw & 0x3FFFu);
        MacRect bounds = mem_.readRect(pm + 6);
        uint32_t hRes = mem_.read32(pm + 22);
        uint32_t vRes = mem_.read32(pm + 26);
        int16_t bpp = static_cast<int16_t>(mem_.read16(pm + 32));
        if (bpp <= 0) bpp = 1;
        uint32_t cTabH = mem_.read32(pm + 42) & 0x00FFFFFFu;

        unionRect(s, bounds);
        s.maxDepth = std::max<int16_t>(s.maxDepth, bpp);
        if (hRes > s.maxHRes) s.maxHRes = hRes;
        if (vRes > s.maxVRes) s.maxVRes = vRes;
        s.pixMapCount++;

        bool suppressBW = (s.verb & 0x0010u) != 0;
        MacRGB16 clut[256]{};
        int clutCnt = 0;
        if (bpp <= 8) {
            if (!cTabH || !colorQD_.readColorTable(cTabH, clut, clutCnt) || clutCnt <= 0) {
                ColorQD::fillStandardMacCLUT(bpp, clut, clutCnt);
            }
        }
        int w = std::min<int>(std::max(0, bounds.width()), 512);
        int h = std::min<int>(std::max(0, bounds.height()), 512);
        if (base && rowBytes > 0 && w > 0 && h > 0) {
            int stepY = std::max(1, h / 64);
            int stepX = std::max(1, w / 64);
            for (int y = 0; y < h; y += stepY) {
                uint32_t rowAddr = base + static_cast<uint32_t>(y) * rowBytes;
                if (rowAddr >= RAM_SIZE) break;
                for (int x = 0; x < w; x += stepX) {
                    MacRGB16 c{};
                    if (bpp == 32) {
                        uint32_t p = rowAddr + static_cast<uint32_t>(x) * 4u;
                        if (p + 4u > RAM_SIZE) break;
                        uint32_t px = mem_.read32(p);
                        uint8_t r8 = static_cast<uint8_t>((px >> 16) & 0xFFu);
                        uint8_t g8 = static_cast<uint8_t>((px >> 8) & 0xFFu);
                        uint8_t b8 = static_cast<uint8_t>(px & 0xFFu);
                        c = {static_cast<uint16_t>(r8 * 257u), static_cast<uint16_t>(g8 * 257u), static_cast<uint16_t>(b8 * 257u)};
                    } else if (bpp == 16) {
                        uint32_t p = rowAddr + static_cast<uint32_t>(x) * 2u;
                        if (p + 2u > RAM_SIZE) break;
                        uint16_t px = mem_.read16(p);
                        uint16_t r5 = static_cast<uint16_t>((px >> 10) & 0x1Fu);
                        uint16_t g5 = static_cast<uint16_t>((px >> 5) & 0x1Fu);
                        uint16_t b5 = static_cast<uint16_t>(px & 0x1Fu);
                        c = {static_cast<uint16_t>((r5 << 11) | (r5 << 6) | (r5 << 1) | (r5 >> 4)),
                             static_cast<uint16_t>((g5 << 11) | (g5 << 6) | (g5 << 1) | (g5 >> 4)),
                             static_cast<uint16_t>((b5 << 11) | (b5 << 6) | (b5 << 1) | (b5 >> 4))};
                    } else if (bpp == 8) {
                        uint32_t p = rowAddr + static_cast<uint32_t>(x);
                        if (p >= RAM_SIZE) break;
                        uint8_t idx = mem_.read8(p);
                        c = clut[idx % std::max(1, clutCnt)];
                    } else if (bpp == 4) {
                        uint32_t p = rowAddr + static_cast<uint32_t>(x / 2);
                        if (p >= RAM_SIZE) break;
                        uint8_t byte = mem_.read8(p);
                        uint8_t idx = (x & 1) ? (byte & 0x0Fu) : ((byte >> 4) & 0x0Fu);
                        c = clut[idx % std::max(1, clutCnt)];
                    } else {
                        uint32_t p = rowAddr + static_cast<uint32_t>(x / 8);
                        if (p >= RAM_SIZE) break;
                        uint8_t bit = (mem_.read8(p) >> (7 - (x & 7))) & 1u;
                        c = clut[bit % std::max(1, clutCnt)];
                    }
                    addUniqueColor(s.uniquePalette, c, suppressBW);
                }
            }
        }
        return true;
    };

    auto analyzePict = [&](PictInfoSession& s, uint32_t picH) -> bool {
        picH &= 0x00FFFFFFu;
        uint32_t pp = picH ? (mem_.derefHandle(picH) & 0x00FFFFFFu) : 0u;
        uint32_t sz = picH ? mem_.getHandleSize(picH) : 0u;
        if (!pp || sz < 10u || pp + sz > RAM_SIZE) return false;
        MacRect frame = mem_.readRect(pp + 2u);
        unionRect(s, frame);

        bool suppressBW = (s.verb & 0x0010u) != 0;
        bool isV2 = (sz >= 14u && mem_.read16(pp + 10u) == 0x0011u && mem_.read16(pp + 12u) == 0x02FFu);
        if (isV2) {
            s.maxDepth = std::max<int16_t>(s.maxDepth, 8);
            // Check extended v2 header opcode 0x0C00 at +14
            if (sz >= 40u && mem_.read16(pp + 14u) == 0x0C00u) {
                if (mem_.read16(pp + 16u) == 0xFFFEu) {
                    uint32_t hr = mem_.read32(pp + 20u);
                    uint32_t vr = mem_.read32(pp + 24u);
                    if (hr) s.maxHRes = std::max(s.maxHRes, hr);
                    if (vr) s.maxVRes = std::max(s.maxVRes, vr);
                }
            }
            // Light scan of common v2 opcodes for colors & primitive counts
            uint32_t off = (sz >= 40u && mem_.read16(pp + 14u) == 0x0C00u) ? 40u : 14u;
            int guard = 0;
            while (off + 2u <= sz && guard++ < 512) {
                if (off & 1u) off++;
                if (off + 2u > sz) break;
                uint16_t op = mem_.read16(pp + off);
                off += 2u;
                if (op == 0x00FFu) break; // EndOfPicture
                if (op == 0x0000u) continue; // NOP
                if (op == 0x001Au || op == 0x001Bu) { // RGBFgCol / RGBBkCol
                    if (off + 6u <= sz) {
                        addUniqueColor(s.uniquePalette,
                                       {mem_.read16(pp + off), mem_.read16(pp + off + 2u), mem_.read16(pp + off + 4u)},
                                       suppressBW);
                        off += 6u;
                    }
                } else if (op >= 0x0030u && op <= 0x0034u) { s.rectCount++; off += 8u; }
                else if (op >= 0x0040u && op <= 0x0044u) { s.rRectCount++; off += 8u; }
                else if (op >= 0x0050u && op <= 0x0054u) { s.ovalCount++; off += 8u; }
                else if (op >= 0x0060u && op <= 0x0064u) { s.arcCount++; off += 12u; }
                else if (op == 0x0020u) { s.lineCount++; off += 8u; }
                else if (op == 0x0021u) { s.lineCount++; off += 4u; }
                else if (op == 0x00A0u) { s.commentCount++; off += 2u; }
                else if (op == 0x00A1u && off + 4u <= sz) { s.commentCount++; uint16_t len = mem_.read16(pp + off + 2u); off += 4u + len; }
                else if (op == 0x009Au) { s.pixMapCount++; s.maxDepth = std::max<int16_t>(s.maxDepth, 16); break; }
                else if (op == 0x0098u || op == 0x0099u) { s.pixMapCount++; break; }
                else if (op == 0x0090u || op == 0x0091u) { s.bitMapCount++; break; }
                else break;
            }
        } else {
            // PICT v1
            uint32_t off = (sz >= 12u && mem_.read8(pp + 10u) == 0x11u && mem_.read8(pp + 11u) == 0x01u) ? 12u : 10u;
            int guard = 0;
            while (off < sz && guard++ < 256) {
                uint8_t op = mem_.read8(pp + off++);
                if (op == 0xFFu) break;
                if (op == 0x00u) continue;
                if (op >= 0x30u && op <= 0x34u) { s.rectCount++; off += 8u; }
                else if (op >= 0x40u && op <= 0x44u) { s.rRectCount++; off += 8u; }
                else if (op >= 0x50u && op <= 0x54u) { s.ovalCount++; off += 8u; }
                else if (op == 0x20u) { s.lineCount++; off += 8u; }
                else if (op == 0xA0u) { s.commentCount++; off += 2u; }
                else if (op == 0xA1u && off + 4u <= sz) { s.commentCount++; uint16_t len = mem_.read16(pp + off + 2u); off += 4u + len; }
                else break;
            }
        }
        if (s.uniquePalette.empty() && !suppressBW) {
            addUniqueColor(s.uniquePalette, {0xFFFFu, 0xFFFFu, 0xFFFFu}, false);
            addUniqueColor(s.uniquePalette, {0, 0, 0}, false);
        }
        return true;
    };

    auto writePictInfo = [&](const PictInfoSession& s, uint32_t outPtr, int16_t colorsReq) {
        if (!outPtr || outPtr + 104u > RAM_SIZE) return;
        mem_.zeroBytes(outPtr, 104);
        int wantN = std::clamp<int>(colorsReq > 0 ? colorsReq : s.colorsRequested, 1, 256);
        std::vector<MacRGB16> pal = s.uniquePalette;
        if (pal.size() > static_cast<size_t>(wantN)) pal.resize(static_cast<size_t>(wantN));
        uint32_t cTabH = 0;
        uint32_t palH  = 0;
        if ((s.verb & 0x0001u /*returnColorTable*/) && !pal.empty()) {
            cTabH = colorQD_.createColorTableFromRGB(pal.data(), static_cast<int>(pal.size()));
        }
        if ((s.verb & 0x0002u /*returnPalette*/) && !pal.empty()) {
            uint32_t tmpCT = cTabH ? cTabH : colorQD_.createColorTableFromRGB(pal.data(), static_cast<int>(pal.size()));
            palH = colorQD_.newPalette(static_cast<int16_t>(pal.size()), tmpCT, 0x0002 /*pmTolerant*/, 0);
            if (!cTabH && tmpCT) colorQD_.disposeCTable(tmpCT);
        }
        mem_.write16(outPtr + 0, 0u); // version = 0
        mem_.write32(outPtr + 2, static_cast<uint32_t>(s.uniquePalette.size()));
        mem_.write32(outPtr + 6, palH);
        mem_.write32(outPtr + 10, cTabH);
        mem_.write32(outPtr + 14, s.maxHRes);
        mem_.write32(outPtr + 18, s.maxVRes);
        mem_.write16(outPtr + 22, static_cast<uint16_t>(s.maxDepth));
        mem_.writeRect(outPtr + 24, s.bounds);
        mem_.write32(outPtr + 32, s.textCount);
        mem_.write32(outPtr + 36, s.lineCount);
        mem_.write32(outPtr + 40, s.rectCount);
        mem_.write32(outPtr + 44, s.rRectCount);
        mem_.write32(outPtr + 48, s.ovalCount);
        mem_.write32(outPtr + 52, s.arcCount);
        mem_.write32(outPtr + 56, s.polyCount);
        mem_.write32(outPtr + 60, s.regionCount);
        mem_.write32(outPtr + 64, s.bitMapCount);
        mem_.write32(outPtr + 68, s.pixMapCount);
        mem_.write32(outPtr + 72, s.commentCount);
        mem_.write32(outPtr + 76, s.commentCount);
    };

    switch (lowSel) {
        case 0x00u: { // GetPictInfo(picH:4, infoPtr:4, verb:2, colorsReq:2, method:2, version:2) -> OSErr(2) [0x0800]
            cpu_.pop16(); // version
            cpu_.pop16(); // colorPickMethod
            int16_t  colorsReq = static_cast<int16_t>(cpu_.pop16());
            uint16_t verb      = cpu_.pop16();
            uint32_t infoPtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t picH      = cpu_.pop32() & 0x00FFFFFFu;
            PictInfoSession s;
            s.verb = verb;
            s.colorsRequested = colorsReq;
            if (!analyzePict(s, picH)) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-50)));
                return true;
            }
            writePictInfo(s, infoPtr, colorsReq);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x01u: { // GetPixMapInfo(pmH:4, infoPtr:4, verb:2, colorsReq:2, method:2, version:2) -> OSErr(2) [0x0801]
            cpu_.pop16(); // version
            cpu_.pop16(); // colorPickMethod
            int16_t  colorsReq = static_cast<int16_t>(cpu_.pop16());
            uint16_t verb      = cpu_.pop16();
            uint32_t infoPtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t pmH       = cpu_.pop32() & 0x00FFFFFFu;
            PictInfoSession s;
            s.verb = verb;
            s.colorsRequested = colorsReq;
            if (!analyzePixMap(s, pmH)) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(-50)));
                return true;
            }
            writePictInfo(s, infoPtr, colorsReq);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x02u: { // NewPictInfo(VAR id:4, verb:2, colorsReq:2, method:2, version:2) -> OSErr(2) [0x0602]
            cpu_.pop16(); // version
            cpu_.pop16(); // colorPickMethod
            int16_t  colorsReq = static_cast<int16_t>(cpu_.pop16());
            uint16_t verb      = cpu_.pop16();
            uint32_t idOut     = cpu_.pop32() & 0x00FFFFFFu;
            PictInfoSession s;
            s.id = nextPictInfoId_++;
            s.verb = verb;
            s.colorsRequested = colorsReq;
            uint32_t id = s.id;
            pictInfoSessions_[id] = std::move(s);
            if (idOut && idOut + 4u <= RAM_SIZE) mem_.write32(idOut, id);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x03u: { // RecordPictInfo(id:4, picH:4) -> OSErr(2) [0x0403]
            uint32_t picH = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t id   = cpu_.pop32();
            auto it = pictInfoSessions_.find(id);
            if (it == pictInfoSessions_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(pictInfoIDError));
                return true;
            }
            bool ok = analyzePict(it->second, picH);
            mem_.write16(cpu_.a[7], ok ? 0u : static_cast<uint16_t>(static_cast<int16_t>(-50)));
            return true;
        }
        case 0x04u: { // RecordPixMapInfo(id:4, pmH:4) -> OSErr(2) [0x0404]
            uint32_t pmH = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t id  = cpu_.pop32();
            auto it = pictInfoSessions_.find(id);
            if (it == pictInfoSessions_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(pictInfoIDError));
                return true;
            }
            bool ok = analyzePixMap(it->second, pmH);
            mem_.write16(cpu_.a[7], ok ? 0u : static_cast<uint16_t>(static_cast<int16_t>(-50)));
            return true;
        }
        case 0x05u: { // RetrievePictInfo(id:4, infoPtr:4, colorsReq:2) -> OSErr(2) [0x0505]
            int16_t  colorsReq = static_cast<int16_t>(cpu_.pop16());
            uint32_t infoPtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t id        = cpu_.pop32();
            auto it = pictInfoSessions_.find(id);
            if (it == pictInfoSessions_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(pictInfoIDError));
                return true;
            }
            writePictInfo(it->second, infoPtr, colorsReq);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x06u: { // DisposePictInfo / DisposPictInfo(id:4) -> OSErr(2) [0x0206]
            uint32_t id = cpu_.pop32();
            auto it = pictInfoSessions_.find(id);
            if (it == pictInfoSessions_.end()) {
                mem_.write16(cpu_.a[7], static_cast<uint16_t>(pictInfoIDError));
                return true;
            }
            pictInfoSessions_.erase(it);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        default: {
            uint32_t paramWords = (sel >> 8) & 0xFFu;
            cpu_.a[7] += paramWords * 2u;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
    }
}

bool Toolbox::handleCommToolboxDispatch() {
    // Mac OS 7.5.5 Communications Toolbox (_CommToolboxDispatch / 0xA08B)
    // A0 -> parameter block whose word at +0 is the manager+routine selector; result returned in D0.
    // Managers: 0x01xx=CTBUtilities, 0x02xx=CM, 0x03xx=FT, 0x04xx=TM, 0x05xx=CRM.
    uint32_t pb = cpu_.a[0] & 0x00FFFFFFu;
    if (!pb || pb + 2u > RAM_SIZE) {
        cpu_.d[0] = static_cast<uint32_t>(-50);
        cpu_.setNZ(cpu_.d[0], 2);
        return true;
    }
    uint16_t sel = mem_.read16(pb + 0);
    auto syncCrmHeader = [&]() {
        if (!crmHeaderPtr_) crmHeaderPtr_ = mem_.newPtr(10, true);
        if (crmHeaderPtr_) {
            mem_.write16(crmHeaderPtr_ + 0, 0);
            mem_.write32(crmHeaderPtr_ + 2, crmQueue_.empty() ? 0u : crmQueue_.front());
            mem_.write32(crmHeaderPtr_ + 6, crmQueue_.empty() ? 0u : crmQueue_.back());
        }
    };

    uint32_t ret = 0;
    switch (sel) {
        case 0x0101u: // InitCTBUtilities
            ret = 0;
            break;
        case 0x0102u: // CTBGetCTBVersion
            ret = 0x0002u;
            break;
        case 0x0201u: // InitCM
            cmInited_ = true;
            ret = 0;
            break;
        case 0x0202u: // CMGetCMVersion
            ret = 0x0002u;
            break;
        case 0x0203u: // CMGetProcID
            ret = static_cast<uint32_t>(static_cast<int32_t>(-1));
            break;
        case 0x0301u: // InitFT
            ftInited_ = true;
            ret = 0;
            break;
        case 0x0302u: // FTGetFTVersion
            ret = 0x0002u;
            break;
        case 0x0303u: // FTGetProcID
            ret = static_cast<uint32_t>(static_cast<int32_t>(-1));
            break;
        case 0x0401u: // InitTM
            tmInited_ = true;
            ret = 0;
            break;
        case 0x0402u: // TMGetTMVersion
            ret = 0x0002u;
            break;
        case 0x0403u: // TMGetProcID
            ret = static_cast<uint32_t>(static_cast<int32_t>(-1));
            break;
        case 0x0501u: // InitCRM
            crmInited_ = true;
            syncCrmHeader();
            ret = 0;
            break;
        case 0x0502u: // CRMGetHeader -> QHdrPtr
            syncCrmHeader();
            ret = crmHeaderPtr_;
            break;
        case 0x0503u: { // CRMInstall(pb+2: QElemPtr)
            uint32_t qel = (pb + 6u <= RAM_SIZE) ? (mem_.read32(pb + 2) & 0x00FFFFFFu) : 0u;
            if (qel) {
                if (!crmQueue_.empty()) mem_.write32(crmQueue_.back() + 0, qel);
                mem_.write32(qel + 0, 0u);
                crmQueue_.push_back(qel);
                syncCrmHeader();
            }
            ret = 0;
            break;
        }
        case 0x0504u: { // CRMRemove(pb+2: QElemPtr) -> OSErr
            uint32_t qel = (pb + 6u <= RAM_SIZE) ? (mem_.read32(pb + 2) & 0x00FFFFFFu) : 0u;
            auto it = std::find(crmQueue_.begin(), crmQueue_.end(), qel);
            if (it == crmQueue_.end()) {
                ret = static_cast<uint32_t>(static_cast<int32_t>(-1)); // qErr
            } else {
                crmQueue_.erase(it);
                for (size_t i = 0; i < crmQueue_.size(); ++i) {
                    mem_.write32(crmQueue_[i] + 0, (i + 1 < crmQueue_.size()) ? crmQueue_[i + 1] : 0u);
                }
                syncCrmHeader();
                ret = 0;
            }
            break;
        }
        case 0x0505u: { // CRMSearch(pb+2: CRMRecPtr) -> CRMRecPtr
            // CRMRec: +0 qLink(4), +4 qType(2), +6 crmVersion(2), +8 crmPrivate(4), +12 crmReserved(2),
            //         +14 crmDeviceType(4), +18 crmDeviceID(4), +22 crmAttributes(4)
            uint32_t reqPtr = (pb + 6u <= RAM_SIZE) ? (mem_.read32(pb + 2) & 0x00FFFFFFu) : 0u;
            uint32_t wantType = (reqPtr && reqPtr + 22u <= RAM_SIZE) ? mem_.read32(reqPtr + 14) : 0u;
            int32_t  afterId  = (reqPtr && reqPtr + 22u <= RAM_SIZE) ? static_cast<int32_t>(mem_.read32(reqPtr + 18)) : 0;
            uint32_t found = 0;
            int32_t bestId = 0x7FFFFFFF;
            for (uint32_t rec : crmQueue_) {
                if (rec + 22u > RAM_SIZE) continue;
                uint32_t dt = mem_.read32(rec + 14);
                int32_t  id = static_cast<int32_t>(mem_.read32(rec + 18));
                if ((wantType == 0 || dt == wantType) && id > afterId && id < bestId) {
                    bestId = id;
                    found = rec;
                }
            }
            ret = found;
            break;
        }
        case 0x0506u: // CRMGetCRMVersion
            ret = 0x0002u;
            break;
        default:
            ret = 0;
            break;
    }
    cpu_.d[0] = ret;
    cpu_.setNZ(cpu_.d[0], 4);
    return true;
}

bool Toolbox::callGuestRegisterProc(uint32_t procAddr, uint32_t a0, uint32_t d0, int budget) {
    procAddr &= 0x00FFFFFFu;
    if (procAddr < 0x000400u || procAddr + 2u > RAM_SIZE || mem_.read16(procAddr) == 0 ||
        !guestProcFinishTramp_ || guestProcDepth_ >= 2 || cpu_.halted) {
        return false;
    }
    if (cpu_.a[7] < 0x000800u || cpu_.a[7] > RAM_SIZE - 64u) return false;

    uint32_t savedD[8], savedA[8];
    for (int i = 0; i < 8; ++i) { savedD[i] = cpu_.d[i]; savedA[i] = cpu_.a[i]; }
    uint32_t savedPC = cpu_.pc;
    uint16_t savedSR = cpu_.sr;
    bool savedYield  = cpu_.yieldRequested;
    bool savedIdle   = idleYieldFrame_;
    bool savedHalted = cpu_.halted;
    std::string savedErr = cpu_.lastError;
    uint32_t savedTrampRet = trampolineReturnPC_;
    uint32_t savedPort = currentPort_;
    uint32_t savedCurrentA5 = mem_.read32(lm::CurrentA5);

    if (cpu_.a[5] == 0 && savedCurrentA5) cpu_.a[5] = savedCurrentA5;
    if (cpu_.a[5]) mem_.write32(lm::CurrentA5, cpu_.a[5]);

    // Register-based interrupt-style ABI: A0 = task/record pointer, D0 = selector/stage; returns via RTS
    cpu_.a[0] = a0 & 0x00FFFFFFu;
    cpu_.d[0] = d0;
    cpu_.push32(guestProcFinishTramp_);
    cpu_.pc = procAddr;
    cpu_.yieldRequested = false;
    cpu_.lastError.clear();
    guestProcDepth_++;
    bool prevReturned = guestProcReturned_;
    guestProcReturned_ = false;

    int remaining = std::max(1000, budget);
    while (!guestProcReturned_ && !cpu_.halted && remaining > 0) {
        int ran = cpu_.run(std::min(remaining, 8192));
        remaining -= ran;
        if (ran == 0) break;
    }

    bool ok = guestProcReturned_ && !cpu_.halted && cpu_.lastError.empty();
    guestProcReturned_ = prevReturned;
    guestProcDepth_--;

    for (int i = 0; i < 8; ++i) { cpu_.d[i] = savedD[i]; cpu_.a[i] = savedA[i]; }
    cpu_.pc = savedPC;
    cpu_.sr = savedSR;
    cpu_.yieldRequested = savedYield;
    idleYieldFrame_ = savedIdle;
    cpu_.halted = savedHalted;
    cpu_.lastError = savedErr;
    trampolineReturnPC_ = savedTrampRet;
    mem_.write32(lm::CurrentA5, savedCurrentA5);
    if (currentPort_ != savedPort) {
        currentPort_ = savedPort;
        if (qdGlobalsPtr_ && currentPort_) mem_.write32(qdGlobalsPtr_, currentPort_);
        if (currentPort_) syncQuickDrawFromPort(currentPort_);
    }
    return ok;
}

void Toolbox::syncVBLQueueHeader() {
    // Low-memory VBLQueue (0x0160): QHdr { qFlags:2, qHead:4, qTail:4 } + linked VBLTask.qLink chain
    for (size_t i = 0; i < vblTasks_.size(); ++i) {
        uint32_t tp = vblTasks_[i].taskPtr;
        if (tp + 4u > RAM_SIZE) continue;
        uint32_t next = (i + 1 < vblTasks_.size()) ? vblTasks_[i + 1].taskPtr : 0u;
        mem_.write32(tp + 0, next);
    }
    mem_.write16(0x0160, 0);
    mem_.write32(0x0162, vblTasks_.empty() ? 0u : vblTasks_.front().taskPtr);
    mem_.write32(0x0166, vblTasks_.empty() ? 0u : vblTasks_.back().taskPtr);
}

void Toolbox::pumpVBLTasks() {
    if (vblTasks_.empty() || guestProcDepth_ > 0 || cpu_.halted) return;
    std::vector<uint32_t> snapshot;
    snapshot.reserve(vblTasks_.size());
    for (const auto& e : vblTasks_) snapshot.push_back(e.taskPtr);

    std::vector<uint32_t> toRemove;
    for (uint32_t tp : snapshot) {
        if (!appRunning_ || cpu_.halted) break;
        bool stillQueued = std::any_of(vblTasks_.begin(), vblTasks_.end(),
                                       [tp](const VBLTaskEntry& e) { return e.taskPtr == tp; });
        if (!stillQueued) continue; // removed by an earlier callback via _VRemove
        if (tp + 14u > RAM_SIZE) { toRemove.push_back(tp); continue; }
        int16_t cnt = static_cast<int16_t>(mem_.read16(tp + 10));
        if (cnt <= 0) { toRemove.push_back(tp); continue; }
        cnt = static_cast<int16_t>(cnt - 1);
        mem_.write16(tp + 10, static_cast<uint16_t>(cnt));
        if (cnt != 0) continue;

        uint32_t vblAddr = mem_.read32(tp + 6) & 0x00FFFFFFu;
        bool ok = callGuestRegisterProc(vblAddr, tp, 0);
        if (ok) vblCallbackCount_++;
        // Completed tasks that did not reload vblCount (or faulted) are removed from the VBL queue
        if (!ok || static_cast<int16_t>(mem_.read16(tp + 10)) <= 0) toRemove.push_back(tp);
    }
    if (!toRemove.empty()) {
        vblTasks_.erase(std::remove_if(vblTasks_.begin(), vblTasks_.end(),
                                       [&](const VBLTaskEntry& e) {
                                           return std::find(toRemove.begin(), toRemove.end(), e.taskPtr) != toRemove.end();
                                       }),
                        vblTasks_.end());
        for (uint32_t tp : toRemove) {
            if (tp + 4u <= RAM_SIZE) mem_.write32(tp + 0, 0);
        }
        syncVBLQueueHeader();
    }
}

bool Toolbox::isSpeechActive(const SpeechChannelRec& ch) const {
    return ch.paused || (ch.busyUntilTick > ticks_);
}

void Toolbox::stopSpeaking(SpeechChannelRec& ch) {
    ch.busyUntilTick = 0;
    ch.paused = false;
    ch.pausedRemainTicks = 0;
    if (audio_) audio_->stopChannel(MacAudio::SPEECH_CHANNEL + ch.audioIndex);
}

void Toolbox::startSpeaking(SpeechChannelRec& ch, const std::string& text) {
    stopSpeaking(ch);
    ch.text = text;
    ch.startTick = ticks_;
    double wpm = static_cast<double>(ch.rate) / 65536.0;
    double pitch = static_cast<double>(ch.pitch) / 65536.0;
    double secs = MacAudio::estimateSpeechSeconds(text, wpm);
    uint32_t durTicks = (secs > 0.0) ? std::max<uint32_t>(1u, static_cast<uint32_t>(std::ceil(secs * 60.0))) : 0u;
    ch.busyUntilTick = durTicks ? (ticks_ + durTicks) : 0u;
    lastSpokenText_ = text;
    speechUtteranceCount_++;
    if (audio_ && durTicks) {
        audio_->playSpeech(text, ch.voiceIdx, wpm, pitch, MacAudio::SPEECH_CHANNEL + ch.audioIndex);
    }
}

bool Toolbox::handleSpeechManager() {
    // Mac OS 7.5.5 Speech Synthesis Manager (_SoundDispatch 0xA800, D0 = (paramWords<<24)|(sel<<16)|0x000C)
    uint8_t sel = static_cast<uint8_t>((cpu_.d[0] >> 16) & 0xFFu);
    constexpr int16_t kVoiceNotFound = -244;
    constexpr int16_t kSiUnknownInfoType = -231;
    constexpr uint32_t kGala = 0x67616C61u; // 'gala' MacinTalk synthesizer creator

    struct VoiceDef { const char* name; int16_t gender; int16_t age; double pitch; const char* comment; };
    static const VoiceDef kVoices[4] = {
        {"Fred",     1, 30, 46.0, "I sure like being inside this fancy computer."},
        {"Victoria", 2, 35, 56.0, "Isn't it nice to have a computer that will talk to you?"},
        {"Zarvox",   0,  1, 40.0, "That looks like a peaceful planet."},
        {"Trinoids", 0,  1, 48.0, "We cannot communicate with these carbon units."},
    };

    auto resolveVoice = [&](uint32_t voicePtr) -> int {
        voicePtr &= 0x00FFFFFFu;
        if (!voicePtr) return 0; // system default voice (Fred)
        if (voicePtr + 8u > RAM_SIZE) return -1;
        uint32_t creator = mem_.read32(voicePtr + 0);
        uint32_t id = mem_.read32(voicePtr + 4);
        if (creator == kGala && id >= 1u && id <= 4u) return static_cast<int>(id - 1u);
        return -1;
    };
    auto writeVoiceDesc = [&](int vi, uint32_t dst, uint32_t maxLen) {
        if (!dst || vi < 0 || vi > 3) return;
        constexpr uint32_t kDescLen = 362;
        uint32_t n = std::min<uint32_t>(maxLen ? maxLen : kDescLen, kDescLen);
        if (dst + n > RAM_SIZE) return;
        std::vector<uint8_t> buf(kDescLen, 0);
        auto put32 = [&](uint32_t off, uint32_t v) {
            buf[off] = static_cast<uint8_t>(v >> 24); buf[off + 1] = static_cast<uint8_t>(v >> 16);
            buf[off + 2] = static_cast<uint8_t>(v >> 8); buf[off + 3] = static_cast<uint8_t>(v);
        };
        auto put16 = [&](uint32_t off, int16_t v) {
            buf[off] = static_cast<uint8_t>(static_cast<uint16_t>(v) >> 8);
            buf[off + 1] = static_cast<uint8_t>(static_cast<uint16_t>(v) & 0xFFu);
        };
        auto putP = [&](uint32_t off, const std::string& s, size_t maxChars) {
            size_t len = std::min(s.size(), maxChars);
            buf[off] = static_cast<uint8_t>(len);
            for (size_t i = 0; i < len; ++i) buf[off + 1 + i] = static_cast<uint8_t>(s[i]);
        };
        put32(0, kDescLen);                         // length
        put32(4, kGala);                            // voice.creator
        put32(8, static_cast<uint32_t>(vi + 1));    // voice.id
        put32(12, 0x00010500u);                     // version
        putP(16, kVoices[vi].name, 63);             // name (Str63)
        putP(80, kVoices[vi].comment, 255);         // comment (Str255)
        put16(336, kVoices[vi].gender);             // gender
        put16(338, kVoices[vi].age);                // age
        put16(340, 0);                              // script (smRoman)
        put16(342, 0);                              // language (langEnglish)
        put16(344, 0);                              // region (verUS)
        mem_.writeBytes(dst, buf.data(), n);
    };
    auto findCh = [&](uint32_t id) -> SpeechChannelRec* {
        id &= 0x00FFFFFFu;
        if (id == 0) return &systemSpeech_;
        auto it = speechChannels_.find(id);
        return (it != speechChannels_.end()) ? &it->second : nullptr;
    };
    auto readText = [&](uint32_t buf, uint32_t bytes) -> std::string {
        buf &= 0x00FFFFFFu;
        uint32_t n = std::min<uint32_t>(bytes, 32768u);
        if (!buf || buf >= RAM_SIZE) return std::string();
        n = std::min<uint32_t>(n, RAM_SIZE - buf);
        std::string s(n, '\0');
        if (n) mem_.readBytes(buf, s.data(), n);
        return s;
    };
    auto retErr = [&](int16_t e) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(e)); };

    switch (sel) {
        case 0x00: { // SpeechManagerVersion() -> NumVersion(4)
            mem_.write32(cpu_.a[7], 0x01508000u); // Speech Manager 1.5 (Mac OS 7.5.5)
            return true;
        }
        case 0x04: { // MakeVoiceSpec(creator:4, id:4, VAR voice:4) -> OSErr
            uint32_t vp = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t id = cpu_.pop32();
            uint32_t creator = cpu_.pop32();
            if (vp && vp + 8u <= RAM_SIZE) {
                mem_.write32(vp + 0, creator);
                mem_.write32(vp + 4, id);
                retErr(0);
            } else {
                retErr(-50);
            }
            return true;
        }
        case 0x08: { // CountVoices(VAR numVoices:4) -> OSErr
            uint32_t p = cpu_.pop32() & 0x00FFFFFFu;
            if (p && p + 2u <= RAM_SIZE) mem_.write16(p, 4u);
            retErr(0);
            return true;
        }
        case 0x0C: { // GetIndVoice(index:2, VAR voice:4) -> OSErr
            uint32_t vp = cpu_.pop32() & 0x00FFFFFFu;
            int16_t idx = static_cast<int16_t>(cpu_.pop16());
            if (idx < 1 || idx > 4) { retErr(kVoiceNotFound); return true; }
            if (vp && vp + 8u <= RAM_SIZE) {
                mem_.write32(vp + 0, kGala);
                mem_.write32(vp + 4, static_cast<uint32_t>(idx));
            }
            retErr(0);
            return true;
        }
        case 0x10: { // GetVoiceDescription(voice:4, VAR info:4, infoLength:4) -> OSErr
            uint32_t len = cpu_.pop32();
            uint32_t info = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t vp = cpu_.pop32();
            int vi = resolveVoice(vp);
            if (vi < 0) { retErr(kVoiceNotFound); return true; }
            writeVoiceDesc(vi, info, len);
            retErr(0);
            return true;
        }
        case 0x14: { // GetVoiceInfo(voice:4, selector:4, voiceInfo:4) -> OSErr
            uint32_t info = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t selector = cpu_.pop32();
            uint32_t vp = cpu_.pop32();
            int vi = resolveVoice(vp);
            if (vi < 0) { retErr(kVoiceNotFound); return true; }
            if (selector == fourCC("desc")) {
                writeVoiceDesc(vi, info, 362u);
                retErr(0);
            } else {
                retErr(kSiUnknownInfoType);
            }
            return true;
        }
        case 0x18: { // NewSpeechChannel(voice:4, VAR chan:4) -> OSErr
            uint32_t chOut = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t vp = cpu_.pop32();
            int vi = resolveVoice(vp);
            if (vi < 0) { retErr(kVoiceNotFound); return true; }
            uint32_t id = mem_.newPtr(8, true);
            if (!id) { retErr(-108); return true; }
            SpeechChannelRec rec;
            rec.id = id & 0x00FFFFFFu;
            rec.audioIndex = nextSpeechAudioIndex_++;
            rec.voiceIdx = vi;
            rec.pitch = static_cast<uint32_t>(kVoices[vi].pitch * 65536.0);
            speechChannels_[rec.id] = rec;
            if (chOut && chOut + 4u <= RAM_SIZE) mem_.write32(chOut, rec.id);
            retErr(0);
            return true;
        }
        case 0x1C: { // DisposeSpeechChannel(chan:4) -> OSErr
            uint32_t id = cpu_.pop32() & 0x00FFFFFFu;
            auto it = speechChannels_.find(id);
            if (it == speechChannels_.end()) { retErr(-50); return true; }
            stopSpeaking(it->second);
            speechChannels_.erase(it);
            mem_.disposePtr(id);
            retErr(0);
            return true;
        }
        case 0x20: { // SpeakString(textToBeSpoken:4 Str255) -> OSErr
            uint32_t sp = cpu_.pop32() & 0x00FFFFFFu;
            std::string text = (sp && sp < RAM_SIZE) ? mem_.readPString(sp) : std::string();
            if (text.empty()) stopSpeaking(systemSpeech_);
            else startSpeaking(systemSpeech_, text);
            retErr(0);
            return true;
        }
        case 0x24:   // SpeakText(chan:4, textBuf:4, textBytes:4) -> OSErr
        case 0x28: { // SpeakBuffer(chan:4, textBuf:4, textBytes:4, controlFlags:4) -> OSErr
            if (sel == 0x28) cpu_.pop32(); // controlFlags
            uint32_t bytes = cpu_.pop32();
            uint32_t buf = cpu_.pop32();
            uint32_t id = cpu_.pop32();
            SpeechChannelRec* ch = findCh(id);
            if (!ch || (id & 0x00FFFFFFu) == 0) { retErr(-50); return true; }
            startSpeaking(*ch, readText(buf, bytes));
            retErr(0);
            return true;
        }
        case 0x2C: { // StopSpeech(chan:4) -> OSErr
            uint32_t id = cpu_.pop32();
            SpeechChannelRec* ch = findCh(id);
            if (!ch) { retErr(-50); return true; }
            stopSpeaking(*ch);
            retErr(0);
            return true;
        }
        case 0x30: { // StopSpeechAt(chan:4, whereToStop:4) -> OSErr
            cpu_.pop32();
            uint32_t id = cpu_.pop32();
            SpeechChannelRec* ch = findCh(id);
            if (!ch) { retErr(-50); return true; }
            stopSpeaking(*ch);
            retErr(0);
            return true;
        }
        case 0x34: { // PauseSpeechAt(chan:4, whereToPause:4) -> OSErr
            cpu_.pop32();
            uint32_t id = cpu_.pop32();
            SpeechChannelRec* ch = findCh(id);
            if (!ch) { retErr(-50); return true; }
            if (!ch->paused && ch->busyUntilTick > ticks_) {
                ch->pausedRemainTicks = ch->busyUntilTick - ticks_;
                ch->paused = true;
                ch->busyUntilTick = 0;
                if (audio_) audio_->stopChannel(MacAudio::SPEECH_CHANNEL + ch->audioIndex);
            }
            retErr(0);
            return true;
        }
        case 0x38: { // ContinueSpeech(chan:4) -> OSErr
            uint32_t id = cpu_.pop32();
            SpeechChannelRec* ch = findCh(id);
            if (!ch) { retErr(-50); return true; }
            if (ch->paused) {
                uint32_t remain = std::max<uint32_t>(1u, ch->pausedRemainTicks);
                double wpm = static_cast<double>(ch->rate) / 65536.0;
                double total = MacAudio::estimateSpeechSeconds(ch->text, wpm) * 60.0;
                double frac = (total > 0.0) ? std::clamp(static_cast<double>(remain) / total, 0.0, 1.0) : 0.0;
                size_t startChar = static_cast<size_t>(static_cast<double>(ch->text.size()) * (1.0 - frac));
                ch->paused = false;
                ch->pausedRemainTicks = 0;
                ch->busyUntilTick = ticks_ + remain;
                if (audio_ && startChar < ch->text.size()) {
                    audio_->playSpeech(ch->text.substr(startChar), ch->voiceIdx, wpm,
                                       static_cast<double>(ch->pitch) / 65536.0,
                                       MacAudio::SPEECH_CHANNEL + ch->audioIndex);
                }
            }
            retErr(0);
            return true;
        }
        case 0x3C:   // SpeechBusy() -> short
        case 0x40: { // SpeechBusySystemWide() -> short
            int16_t n = isSpeechActive(systemSpeech_) ? 1 : 0;
            for (const auto& kv : speechChannels_) {
                if (isSpeechActive(kv.second)) n++;
            }
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(n));
            return true;
        }
        case 0x44:   // SetSpeechRate(chan:4, rate:4 Fixed) -> OSErr
        case 0x4C: { // SetSpeechPitch(chan:4, pitch:4 Fixed) -> OSErr
            uint32_t v = cpu_.pop32();
            uint32_t id = cpu_.pop32();
            SpeechChannelRec* ch = findCh(id);
            if (!ch) { retErr(-50); return true; }
            if (sel == 0x44) ch->rate = std::clamp<uint32_t>(v, 0x00280000u, 0x01F40000u); // 40..500 wpm
            else ch->pitch = std::clamp<uint32_t>(v, 0x00140000u, 0x00640000u);           // MIDI 20..100
            retErr(0);
            return true;
        }
        case 0x48:   // GetSpeechRate(chan:4, VAR rate:4) -> OSErr
        case 0x50: { // GetSpeechPitch(chan:4, VAR pitch:4) -> OSErr
            uint32_t outP = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t id = cpu_.pop32();
            SpeechChannelRec* ch = findCh(id);
            if (!ch) { retErr(-50); return true; }
            if (outP && outP + 4u <= RAM_SIZE) mem_.write32(outP, (sel == 0x48) ? ch->rate : ch->pitch);
            retErr(0);
            return true;
        }
        case 0x54:   // SetSpeechInfo(chan:4, selector:4, speechInfo:4) -> OSErr
        case 0x58: { // GetSpeechInfo(chan:4, selector:4, VAR speechInfo:4) -> OSErr
            uint32_t info = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t selector = cpu_.pop32();
            uint32_t id = cpu_.pop32();
            SpeechChannelRec* ch = findCh(id);
            if (!ch) { retErr(-50); return true; }
            bool isGet = (sel == 0x58);
            if (info && info + 4u > RAM_SIZE) { retErr(-50); return true; }
            if (selector == fourCC("stat")) { // soStatus -> SpeechStatusInfo
                if (!isGet) { retErr(kSiUnknownInfoType); return true; }
                if (info && info + 8u <= RAM_SIZE) {
                    bool busy = isSpeechActive(*ch);
                    uint32_t left = 0;
                    if (busy && !ch->text.empty()) {
                        double wpm = static_cast<double>(ch->rate) / 65536.0;
                        double total = std::max(1.0, MacAudio::estimateSpeechSeconds(ch->text, wpm) * 60.0);
                        uint32_t rem = ch->paused ? ch->pausedRemainTicks
                                                  : (ch->busyUntilTick > ticks_ ? ch->busyUntilTick - ticks_ : 0u);
                        left = static_cast<uint32_t>(std::ceil(static_cast<double>(ch->text.size()) *
                                                               std::clamp(static_cast<double>(rem) / total, 0.0, 1.0)));
                    }
                    mem_.write8(info + 0, busy ? 1u : 0u);       // outputBusy
                    mem_.write8(info + 1, ch->paused ? 1u : 0u); // outputPaused
                    mem_.write32(info + 2, left);                // inputBytesLeft
                    mem_.write16(info + 6, 0);                   // phonemeCode
                }
                retErr(0);
            } else if (selector == fourCC("rate")) { // soRate
                if (isGet) { if (info) mem_.write32(info, ch->rate); }
                else if (info) ch->rate = std::clamp<uint32_t>(mem_.read32(info), 0x00280000u, 0x01F40000u);
                retErr(0);
            } else if (selector == fourCC("pbas")) { // soPitchBase
                if (isGet) { if (info) mem_.write32(info, ch->pitch); }
                else if (info) ch->pitch = std::clamp<uint32_t>(mem_.read32(info), 0x00140000u, 0x00640000u);
                retErr(0);
            } else if (selector == fourCC("refc")) { // soRefCon
                if (isGet) { if (info) mem_.write32(info, ch->refCon); }
                else ch->refCon = info;
                retErr(0);
            } else if (selector == fourCC("cvox")) { // soCurrentVoice
                if (isGet) {
                    if (info && info + 8u <= RAM_SIZE) {
                        mem_.write32(info + 0, kGala);
                        mem_.write32(info + 4, static_cast<uint32_t>(ch->voiceIdx + 1));
                    }
                    retErr(0);
                } else {
                    int vi = resolveVoice(info);
                    if (vi < 0) { retErr(kVoiceNotFound); return true; }
                    ch->voiceIdx = vi;
                    retErr(0);
                }
            } else {
                retErr(kSiUnknownInfoType);
            }
            return true;
        }
        default: {
            uint32_t paramWords = (cpu_.d[0] >> 24) & 0xFFu;
            cpu_.a[7] += paramWords * 2u;
            retErr(0);
            return true;
        }
    }
}

bool Toolbox::handleShutDown() {
    // Mac OS 7.5.5 Shutdown Manager (_ShutDown 0xA895): selector word on top of stack
    //   1 = ShutDwnPower, 2 = ShutDwnStart, 3 = ShutDwnInstall(proc, flags), 4 = ShutDwnRemove(proc)
    uint16_t sel = cpu_.pop16();
    switch (sel) {
        case 3: { // ShutDwnInstall(shutDownProc:4, flags:2)
            uint16_t flags = cpu_.pop16();
            uint32_t proc = cpu_.pop32() & 0x00FFFFFFu;
            if (proc) {
                shutdownProcs_.erase(std::remove_if(shutdownProcs_.begin(), shutdownProcs_.end(),
                                                    [proc](const ShutdownProcEntry& e) { return e.proc == proc; }),
                                     shutdownProcs_.end());
                shutdownProcs_.push_back({proc, flags});
            }
            return true;
        }
        case 4: { // ShutDwnRemove(shutDownProc:4)
            uint32_t proc = cpu_.pop32() & 0x00FFFFFFu;
            shutdownProcs_.erase(std::remove_if(shutdownProcs_.begin(), shutdownProcs_.end(),
                                                [proc](const ShutdownProcEntry& e) { return e.proc == proc; }),
                                 shutdownProcs_.end());
            return true;
        }
        case 1:   // ShutDwnPower
        case 2: { // ShutDwnStart (restart)
            bool restart = (sel == 2);
            const uint16_t stages[3] = {0x0008u /*sdOnDrivers*/, 0x0004u /*sdOnUnmount*/,
                                        static_cast<uint16_t>(restart ? 0x0002u /*sdOnRestart*/ : 0x0001u /*sdOnPowerOff*/)};
            std::vector<ShutdownProcEntry> procs = shutdownProcs_;
            for (uint16_t stage : stages) {
                for (const auto& p : procs) {
                    if ((p.flags & stage) != 0 && appRunning_) {
                        callGuestRegisterProc(p.proc, 0, stage);
                    }
                }
            }
            stopApplication();
            shutdownRequested_ = restart ? 2 : 1;
            if (onExitToShell) onExitToShell();
            return true;
        }
        default:
            return true;
    }
}

// --- Icon Utilities (_IconDispatch 0xABC9) ---
namespace {
RGBColor iconClut8(uint8_t i) {
    // Standard Macintosh 8-bit system palette: 6x6x6 cube + red/green/blue/gray ramps + black
    if (i < 215) {
        int r = 5 - i / 36, g = 5 - (i / 6) % 6, b = 5 - i % 6;
        return {static_cast<uint8_t>(r * 0x33), static_cast<uint8_t>(g * 0x33), static_cast<uint8_t>(b * 0x33)};
    }
    if (i == 255) return {0, 0, 0};
    static constexpr uint8_t kRamp[10] = {0xEE, 0xDD, 0xBB, 0xAA, 0x88, 0x77, 0x55, 0x44, 0x22, 0x11};
    int k = i - 215;
    uint8_t v = kRamp[k % 10];
    switch (k / 10) {
        case 0: return {v, 0, 0};
        case 1: return {0, v, 0};
        case 2: return {0, 0, v};
        default: return {v, v, v};
    }
}
RGBColor iconClut4(uint8_t i) {
    static constexpr uint8_t kClut4[16][3] = {
        {0xFF, 0xFF, 0xFF}, {0xFC, 0xF3, 0x05}, {0xFF, 0x64, 0x02}, {0xDD, 0x08, 0x06},
        {0xF2, 0x08, 0x84}, {0x46, 0x00, 0xA5}, {0x00, 0x00, 0xD4}, {0x02, 0xAB, 0xEA},
        {0x1F, 0xB7, 0x14}, {0x00, 0x64, 0x11}, {0x56, 0x2C, 0x05}, {0x90, 0x71, 0x3A},
        {0xC0, 0xC0, 0xC0}, {0x80, 0x80, 0x80}, {0x40, 0x40, 0x40}, {0x00, 0x00, 0x00}};
    const auto& c = kClut4[i & 15];
    return {c[0], c[1], c[2]};
}
struct IconPick {
    int size = 0;
    std::vector<uint8_t> bits;  // 1-bit icon (size*size/8)
    std::vector<uint8_t> mask;  // 1-bit mask (size*size/8)
    const std::vector<uint8_t>* c8 = nullptr;
    const std::vector<uint8_t>* c4 = nullptr;
};
const std::vector<uint8_t>* iconFamFind(const std::vector<std::pair<uint32_t, std::vector<uint8_t>>>& fam,
                                        uint32_t type, size_t minSize) {
    for (const auto& e : fam) {
        if (e.first == type && e.second.size() >= minSize) return &e.second;
    }
    return nullptr;
}
bool pickIconFromFamily(const std::vector<std::pair<uint32_t, std::vector<uint8_t>>>& fam, int rectW, int rectH,
                        IconPick& p) {
    const auto* large = iconFamFind(fam, fourCC("ICN#"), 128);
    const auto* small = iconFamFind(fam, fourCC("ics#"), 32);
    bool useSmall = small && (!large || std::min(rectW, rectH) <= 16);
    if (!useSmall && !large) return false;
    p = IconPick{};
    p.size = useSmall ? 16 : 32;
    size_t plane = useSmall ? 32u : 128u;
    const auto* bw = useSmall ? small : large;
    p.bits.assign(bw->begin(), bw->begin() + static_cast<ptrdiff_t>(plane));
    if (bw->size() >= plane * 2) p.mask.assign(bw->begin() + static_cast<ptrdiff_t>(plane), bw->begin() + static_cast<ptrdiff_t>(plane * 2));
    else p.mask.assign(plane, 0xFF);
    p.c8 = iconFamFind(fam, useSmall ? fourCC("ics8") : fourCC("icl8"), useSmall ? 256u : 1024u);
    p.c4 = iconFamFind(fam, useSmall ? fourCC("ics4") : fourCC("icl4"), useSmall ? 128u : 512u);
    return true;
}
MacRect alignIconRect(const MacRect& r, int16_t align, int size) {
    int w = r.width(), h = r.height();
    if (w <= 0 || h <= 0 || size <= 0) return MacRect{0, 0, 0, 0};
    int d = ((align & 0x0F) == 0 && !(w == size && h == size)) ? std::min(w, h) // atNone: scale to fit
                                                               : std::min({size, w, h});
    int v = align & 0x03, hz = align & 0x0C;
    int top  = (v == 2) ? r.top : (v == 3) ? r.bottom - d : r.top + (h - d) / 2;
    int left = (hz == 0x08) ? r.left : (hz == 0x0C) ? r.right - d : r.left + (w - d) / 2;
    MacRect out;
    out.top = static_cast<int16_t>(top);
    out.left = static_cast<int16_t>(left);
    out.bottom = static_cast<int16_t>(top + d);
    out.right = static_cast<int16_t>(left + d);
    return out;
}
inline bool iconBit(const std::vector<uint8_t>& plane, int size, int x, int y) {
    size_t idx = static_cast<size_t>(y * (size / 8) + (x >> 3));
    return idx < plane.size() && (plane[idx] & (0x80u >> (x & 7))) != 0;
}
} // namespace

void Toolbox::resetFinderLabels() {
    static const struct { uint16_t r, g, b; const char* name; } kLabels[8] = {
        {0x0000, 0x0000, 0x0000, "None"},      {0xFFFF, 0x6666, 0x0000, "Essential"},
        {0xDD6B, 0x08C2, 0x06A2, "Hot"},       {0xF2D7, 0x0856, 0x84EC, "In Progress"},
        {0x0241, 0xAB54, 0xEAFF, "Cool"},      {0x0000, 0x0000, 0xD400, "Personal"},
        {0x1F21, 0xB793, 0x1431, "Project 1"}, {0x5600, 0x2C9D, 0x0524, "Project 2"}};
    for (size_t i = 0; i < 8; ++i) {
        finderLabels_[i].r = kLabels[i].r;
        finderLabels_[i].g = kLabels[i].g;
        finderLabels_[i].b = kLabels[i].b;
        finderLabels_[i].name = kLabels[i].name;
    }
}

Toolbox::IconFamilyBytes Toolbox::iconFamilyFromID(int16_t resID) {
    IconFamilyBytes fam;
    static const char* const kTypes[] = {"ICN#", "icl4", "icl8", "ics#", "ics4", "ics8"};
    for (const char* t : kTypes) {
        uint32_t h = loadResourceHandle(fourCC(t), resID);
        if (!h) continue;
        uint32_t p = mem_.derefHandle(h);
        uint32_t sz = mem_.getHandleSize(h);
        if (!p || !sz || sz > 4096u || p + sz > RAM_SIZE) continue;
        std::vector<uint8_t> bytes(sz);
        mem_.readBytes(p, bytes.data(), sz);
        fam.emplace_back(fourCC(t), std::move(bytes));
    }
    if (fam.empty()) {
        // Legacy 'ICON' fallback (no mask -> opaque square)
        if (uint32_t h = loadResourceHandle(fourCC("ICON"), resID)) {
            uint32_t p = mem_.derefHandle(h);
            if (p && mem_.getHandleSize(h) >= 128u && p + 128u <= RAM_SIZE) {
                std::vector<uint8_t> bytes(128);
                mem_.readBytes(p, bytes.data(), 128);
                fam.emplace_back(fourCC("ICN#"), std::move(bytes));
            }
        }
    }
    return fam;
}

Toolbox::IconFamilyBytes Toolbox::iconFamilyFromSuite(uint32_t suite) {
    IconFamilyBytes fam;
    auto it = iconSuites_.find(suite & 0x00FFFFFFu);
    if (it == iconSuites_.end()) return fam;
    for (const auto& e : it->second.icons) {
        uint32_t h = e.second & 0x00FFFFFFu;
        if (!h || h >= RAM_SIZE) continue;
        uint32_t p = mem_.derefHandle(h);
        uint32_t sz = mem_.getHandleSize(h);
        if (!p || !sz || sz > 4096u || p + sz > RAM_SIZE) continue;
        std::vector<uint8_t> bytes(sz);
        mem_.readBytes(p, bytes.data(), sz);
        fam.emplace_back(e.first, std::move(bytes));
    }
    return fam;
}

bool Toolbox::iconFamilyHitMask(const MacRect& iconRect, int16_t align, const IconFamilyBytes& fam,
                                MacRect& dst, std::vector<uint8_t>& mask, int& size) const {
    IconPick p;
    if (!pickIconFromFamily(fam, iconRect.width(), iconRect.height(), p)) return false;
    dst = alignIconRect(iconRect, align, p.size);
    if (dst.width() <= 0) return false;
    mask = std::move(p.mask);
    size = p.size;
    return true;
}

bool Toolbox::plotIconFamily(const MacRect& rect, int16_t align, int16_t transform,
                             const IconFamilyBytes& fam, int16_t suiteLabel) {
    IconPick p;
    if (!pickIconFromFamily(fam, rect.width(), rect.height(), p)) return false;
    MacRect d = alignIconRect(rect, align, p.size);
    int D = d.width();
    if (D <= 0) return false;
    syncQuickDrawFromPort(currentPort_);
    const auto& st = qd_.state();
    bool color = qd_.colorMode();
    int base = transform & 0x03;             // ttNone / ttDisabled / ttOffline / ttOpen
    bool selected = (transform & 0x4000) != 0; // ttSelected
    int labelNo = (transform >> 8) & 7;      // ttLabel1..7
    if (labelNo == 0) labelNo = suiteLabel & 7;
    const FinderLabel& lab = finderLabels_[static_cast<size_t>(labelNo)];
    for (int dy = 0; dy < D; ++dy) {
        int sy = dy * p.size / D;
        int py = d.top + dy;
        int gy = py + st.origin.v;
        if (gy < st.clipRect.top || gy >= st.clipRect.bottom) continue;
        for (int dx = 0; dx < D; ++dx) {
            int sx = dx * p.size / D;
            if (!iconBit(p.mask, p.size, sx, sy)) continue;
            int px = d.left + dx;
            int gx = px + st.origin.h;
            if (gx < st.clipRect.left || gx >= st.clipRect.right) continue;
            bool bit = iconBit(p.bits, p.size, sx, sy);
            if (color) {
                RGBColor c;
                if (base == 3) { // ttOpen: outline + dark gray dotted fill
                    c = bit ? RGBColor{0, 0, 0} : (((dx ^ dy) & 1) ? RGBColor{0x55, 0x55, 0x55} : RGBColor{0xDD, 0xDD, 0xDD});
                } else {
                    if (p.c8) c = iconClut8((*p.c8)[static_cast<size_t>(sy * p.size + sx)]);
                    else if (p.c4) {
                        uint8_t byte = (*p.c4)[static_cast<size_t>((sy * p.size + sx) / 2)];
                        c = iconClut4((sx & 1) ? (byte & 0x0F) : (byte >> 4));
                    } else c = bit ? RGBColor{0, 0, 0} : RGBColor{0xFF, 0xFF, 0xFF};
                    if (labelNo) { // label tint: multiply by the Finder label colour
                        c.r = static_cast<uint8_t>(c.r * (lab.r >> 8) / 255);
                        c.g = static_cast<uint8_t>(c.g * (lab.g >> 8) / 255);
                        c.b = static_cast<uint8_t>(c.b * (lab.b >> 8) / 255);
                    }
                    if (base == 1) { c.r = static_cast<uint8_t>((c.r + 0xFF) / 2); c.g = static_cast<uint8_t>((c.g + 0xFF) / 2); c.b = static_cast<uint8_t>((c.b + 0xFF) / 2); }
                    if (base == 2) { c.r = static_cast<uint8_t>((c.r + 0x88) / 2); c.g = static_cast<uint8_t>((c.g + 0x88) / 2); c.b = static_cast<uint8_t>((c.b + 0x88) / 2); }
                }
                if (selected) { c.r = static_cast<uint8_t>(c.r / 2); c.g = static_cast<uint8_t>(c.g / 2); c.b = static_cast<uint8_t>(c.b / 2); }
                qd_.setCPixelLocal(px, py, c, qd_.nearestClutIndex(c));
            } else {
                if (base == 3) bit = bit || (((dx + dy) & 1) == 0);         // open: gray-filled
                if ((base == 1 || base == 2) && bit && ((dx + dy) & 1)) bit = false; // dimmed
                if (selected) bit = !bit;
                qd_.plotPixelLocal(px, py, bit ? QuickDraw::PAT_BLACK : QuickDraw::PAT_WHITE, srcCopy);
            }
        }
    }
    mem_.markVramDirty();
    iconPlotCount_++;
    return true;
}

bool Toolbox::handleIconDispatch() {
    // _IconDispatch (0xABC9): D0.W = (paramWords << 8) | selector (Icons.h)
    uint16_t d0 = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
    uint32_t paramBytes = ((d0 >> 8) & 0xFFu) * 2u;
    uint8_t sel = static_cast<uint8_t>(d0 & 0xFFu);
    constexpr int16_t kParamErr = -50;
    constexpr int16_t kResNotFound = -192;
    constexpr int16_t kNoMaskFoundErr = -1000;
    auto result16 = [&](int16_t v) -> bool { mem_.write16(cpu_.a[7], static_cast<uint16_t>(v)); return true; };
    auto resultBool = [&](bool b) -> bool { mem_.write16(cpu_.a[7], b ? 0x0100u : 0u); return true; };
    auto handleFamily = [&](uint32_t h, uint32_t type, size_t plane) -> IconFamilyBytes {
        IconFamilyBytes fam;
        h &= 0x00FFFFFFu;
        if (!h || h >= RAM_SIZE) return fam;
        uint32_t p = mem_.derefHandle(h);
        uint32_t sz = mem_.getHandleSize(h);
        if (!p || sz < plane || sz > 65536u || p + sz > RAM_SIZE) return fam;
        std::vector<uint8_t> bytes(std::min<size_t>(sz, plane * 2));
        mem_.readBytes(p, bytes.data(), bytes.size());
        if (bytes.size() < plane * 2) bytes.resize(plane * 2, 0xFF); // no mask -> opaque
        fam.emplace_back(type, std::move(bytes));
        return fam;
    };
    // Hit-testing against the (scaled & aligned) icon mask
    auto ptInFamily = [&](uint32_t ptVal, uint32_t rectP, int16_t align, const IconFamilyBytes& fam) -> bool {
        if (!rectP || fam.empty()) return false;
        MacRect dst; std::vector<uint8_t> mask; int size = 0;
        if (!iconFamilyHitMask(mem_.readRect(rectP), align, fam, dst, mask, size)) return false;
        int v = static_cast<int16_t>(ptVal >> 16), h = static_cast<int16_t>(ptVal & 0xFFFFu);
        if (v < dst.top || v >= dst.bottom || h < dst.left || h >= dst.right) return false;
        int D = dst.width();
        return iconBit(mask, size, (h - dst.left) * size / D, (v - dst.top) * size / D);
    };
    auto rectInFamily = [&](uint32_t testP, uint32_t rectP, int16_t align, const IconFamilyBytes& fam) -> bool {
        if (!testP || !rectP || fam.empty()) return false;
        MacRect dst; std::vector<uint8_t> mask; int size = 0;
        if (!iconFamilyHitMask(mem_.readRect(rectP), align, fam, dst, mask, size)) return false;
        MacRect t = mem_.readRect(testP);
        int top = std::max<int>(t.top, dst.top), bottom = std::min<int>(t.bottom, dst.bottom);
        int left = std::max<int>(t.left, dst.left), right = std::min<int>(t.right, dst.right);
        int D = dst.width();
        for (int y = top; y < bottom; ++y)
            for (int x = left; x < right; ++x)
                if (iconBit(mask, size, (x - dst.left) * size / D, (y - dst.top) * size / D)) return true;
        return false;
    };
    auto familyToRgn = [&](uint32_t rgn, uint32_t rectP, int16_t align, const IconFamilyBytes& fam) -> int16_t {
        rgn &= 0x00FFFFFFu;
        if (!rgn || !rectP) return kParamErr;
        MacRect dst; std::vector<uint8_t> mask; int size = 0;
        if (fam.empty() || !iconFamilyHitMask(mem_.readRect(rectP), align, fam, dst, mask, size)) {
            qd_.setEmptyRgn(rgn);
            return kNoMaskFoundErr;
        }
        int D = dst.width();
        std::vector<QuickDraw::RgnBand> bands;
        for (int dy = 0; dy < D; ++dy) {
            int sy = dy * size / D;
            std::vector<int16_t> xs;
            bool in = false;
            for (int dx = 0; dx <= D; ++dx) {
                bool b = dx < D && iconBit(mask, size, dx * size / D, sy);
                if (b != in) { xs.push_back(static_cast<int16_t>(dst.left + dx)); in = b; }
            }
            int16_t y = static_cast<int16_t>(dst.top + dy);
            if (!bands.empty() && bands.back().y1 == y && bands.back().xs == xs) {
                bands.back().y1 = static_cast<int16_t>(y + 1);
            } else if (!xs.empty()) {
                QuickDraw::RgnBand band;
                band.y0 = y;
                band.y1 = static_cast<int16_t>(y + 1);
                band.xs = std::move(xs);
                bands.push_back(std::move(band));
            }
        }
        qd_.writeRegionHandle(rgn, bands);
        return 0;
    };
    auto suiteLabel = [&](uint32_t suite) -> int16_t {
        auto it = iconSuites_.find(suite & 0x00FFFFFFu);
        return it == iconSuites_.end() ? 0 : it->second.label;
    };
    auto newSuite = [&]() -> uint32_t {
        uint32_t h = mem_.newHandle(76, true) & 0x00FFFFFFu; // opaque IconSuite (18 slots + label)
        if (h) iconSuites_[h] = IconSuiteRec{};
        return h;
    };

    switch (sel) {
        case 0x00: { // PlotIconID(theRect, align, transform, theResID) -> OSErr (10B)
            int16_t id        = static_cast<int16_t>(cpu_.pop16());
            int16_t transform = static_cast<int16_t>(cpu_.pop16());
            int16_t align     = static_cast<int16_t>(cpu_.pop16());
            uint32_t rectP    = cpu_.pop32() & 0x00FFFFFFu;
            IconFamilyBytes fam = iconFamilyFromID(id);
            if (fam.empty()) return result16(kResNotFound);
            if (!rectP) return result16(kParamErr);
            return result16(plotIconFamily(mem_.readRect(rectP), align, transform, fam, 0) ? 0 : kNoMaskFoundErr);
        }
        case 0x01: { // GetIconSuite(VAR theIconSuite, theResID, selector) -> OSErr (10B)
            uint32_t selector = cpu_.pop32();
            int16_t id        = static_cast<int16_t>(cpu_.pop16());
            uint32_t suitePtr = cpu_.pop32() & 0x00FFFFFFu;
            static const struct { uint32_t bit; const char* type; } kSel[] = {
                {0x00000001u, "ICN#"}, {0x00000002u, "icl4"}, {0x00000004u, "icl8"},
                {0x00000100u, "ics#"}, {0x00000200u, "ics4"}, {0x00000400u, "ics8"},
                {0x00010000u, "icm#"}, {0x00020000u, "icm4"}, {0x00040000u, "icm8"}};
            uint32_t suite = newSuite();
            if (!suite) { if (suitePtr) mem_.write32(suitePtr, 0); return result16(-108); }
            for (const auto& s : kSel) {
                if (!(selector & s.bit)) continue;
                uint32_t h = loadResourceHandle(fourCC(s.type), id) & 0x00FFFFFFu;
                if (!h) continue;
                iconSuites_[suite].icons.emplace_back(fourCC(s.type), h);
                iconSuites_[suite].resHandles.push_back(h);
            }
            if (suitePtr) mem_.write32(suitePtr, suite);
            return result16(0);
        }
        case 0x02: { // DisposeIconSuite(theIconSuite, disposeData) -> OSErr (6B)
            bool disposeData = (cpu_.pop16() & 0xFF00u) != 0;
            uint32_t suite   = cpu_.pop32() & 0x00FFFFFFu;
            auto it = iconSuites_.find(suite);
            if (it == iconSuites_.end()) return result16(kParamErr);
            if (disposeData) {
                for (const auto& e : it->second.icons) {
                    const auto& rh = it->second.resHandles;
                    if (std::find(rh.begin(), rh.end(), e.second) == rh.end() && e.second) mem_.disposeHandle(e.second);
                }
            }
            iconSuites_.erase(it);
            mem_.disposeHandle(suite);
            return result16(0);
        }
        case 0x03: { // PlotIconSuite(theRect, align, transform, theIconSuite) -> OSErr (12B)
            uint32_t suite    = cpu_.pop32() & 0x00FFFFFFu;
            int16_t transform = static_cast<int16_t>(cpu_.pop16());
            int16_t align     = static_cast<int16_t>(cpu_.pop16());
            uint32_t rectP    = cpu_.pop32() & 0x00FFFFFFu;
            if (!iconSuites_.count(suite) || !rectP) return result16(kParamErr);
            IconFamilyBytes fam = iconFamilyFromSuite(suite);
            return result16(plotIconFamily(mem_.readRect(rectP), align, transform, fam, suiteLabel(suite)) ? 0 : kNoMaskFoundErr);
        }
        case 0x07: { // NewIconSuite(VAR theIconSuite) -> OSErr (4B)
            uint32_t suitePtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t suite = newSuite();
            if (suitePtr) mem_.write32(suitePtr, suite);
            return result16(suite ? 0 : -108);
        }
        case 0x08: { // AddIconToSuite(theIconData, theSuite, theType) -> OSErr (12B)
            uint32_t type  = cpu_.pop32();
            uint32_t suite = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t data  = cpu_.pop32() & 0x00FFFFFFu;
            auto it = iconSuites_.find(suite);
            if (it == iconSuites_.end()) return result16(kParamErr);
            for (auto& e : it->second.icons) {
                if (e.first == type) { e.second = data; return result16(0); }
            }
            it->second.icons.emplace_back(type, data);
            return result16(0);
        }
        case 0x09: { // GetIconFromSuite(VAR theIconData, theSuite, theType) -> OSErr (12B)
            uint32_t type    = cpu_.pop32();
            uint32_t suite   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t dataPtr = cpu_.pop32() & 0x00FFFFFFu;
            auto it = iconSuites_.find(suite);
            if (it != iconSuites_.end()) {
                for (const auto& e : it->second.icons) {
                    if (e.first == type && e.second) {
                        if (dataPtr) mem_.write32(dataPtr, e.second);
                        return result16(0);
                    }
                }
            }
            if (dataPtr) mem_.write32(dataPtr, 0);
            return result16(kParamErr);
        }
        case 0x0A: { // ForEachIconDo(theSuite, selector, action, yourDataPtr) -> OSErr (16B)
            uint32_t yourData = cpu_.pop32();
            uint32_t action   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t selector = cpu_.pop32();
            uint32_t suite    = cpu_.pop32() & 0x00FFFFFFu;
            auto it = iconSuites_.find(suite);
            if (it == iconSuites_.end()) return result16(kParamErr);
            static const struct { uint32_t bit; const char* type; } kSel[] = {
                {0x00000001u, "ICN#"}, {0x00000002u, "icl4"}, {0x00000004u, "icl8"},
                {0x00000100u, "ics#"}, {0x00000200u, "ics4"}, {0x00000400u, "ics8"},
                {0x00010000u, "icm#"}, {0x00020000u, "icm4"}, {0x00040000u, "icm8"}};
            uint32_t slot = mem_.newPtr(4, true);
            int16_t err = 0;
            for (const auto& s : kSel) {
                if (!(selector & s.bit) || !slot) continue;
                uint32_t type = fourCC(s.type);
                uint32_t cur = 0;
                auto sit = iconSuites_.find(suite);
                if (sit == iconSuites_.end()) break;
                for (const auto& e : sit->second.icons) if (e.first == type) cur = e.second;
                mem_.write32(slot, cur);
                // Pascal: FUNCTION Action(theType: ResType; VAR theIcon: Handle; yourDataPtr: Ptr): OSErr
                err = invokeAEHandlerProc(action, type, slot, yourData);
                uint32_t updated = mem_.read32(slot) & 0x00FFFFFFu;
                sit = iconSuites_.find(suite);
                if (sit != iconSuites_.end() && updated != cur) {
                    bool found = false;
                    for (auto& e : sit->second.icons) if (e.first == type) { e.second = updated; found = true; }
                    if (!found && updated) sit->second.icons.emplace_back(type, updated);
                }
                if (err) break;
            }
            if (slot) mem_.disposePtr(slot);
            return result16(err);
        }
        case 0x0B:   // GetLabel(labelNumber, VAR labelColor, VAR labelString) -> OSErr (10B)
        case 0x0C: { // SetLabel(labelNumber, labelColor, labelString) -> OSErr (10B)
            uint32_t strPtr   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t colorPtr = cpu_.pop32() & 0x00FFFFFFu;
            int16_t labelNo   = static_cast<int16_t>(cpu_.pop16());
            if (labelNo < 0 || labelNo > 7 || (sel == 0x0C && labelNo == 0)) return result16(kParamErr);
            FinderLabel& lab = finderLabels_[static_cast<size_t>(labelNo)];
            if (sel == 0x0B) {
                if (colorPtr) { mem_.write16(colorPtr, lab.r); mem_.write16(colorPtr + 2, lab.g); mem_.write16(colorPtr + 4, lab.b); }
                if (strPtr) mem_.writePString(strPtr, lab.name);
            } else {
                if (colorPtr) { lab.r = mem_.read16(colorPtr); lab.g = mem_.read16(colorPtr + 2); lab.b = mem_.read16(colorPtr + 4); }
                if (strPtr) lab.name = mem_.readPString(strPtr);
            }
            return result16(0);
        }
        case 0x0D: { // PtInIconID(testPt, iconRect, align, iconID) -> Boolean (12B)
            int16_t id     = static_cast<int16_t>(cpu_.pop16());
            int16_t align  = static_cast<int16_t>(cpu_.pop16());
            uint32_t rectP = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t pt    = cpu_.pop32();
            return resultBool(ptInFamily(pt, rectP, align, iconFamilyFromID(id)));
        }
        case 0x0E: { // PtInIconSuite(testPt, iconRect, align, theIconSuite) -> Boolean (14B)
            uint32_t suite = cpu_.pop32() & 0x00FFFFFFu;
            int16_t align  = static_cast<int16_t>(cpu_.pop16());
            uint32_t rectP = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t pt    = cpu_.pop32();
            return resultBool(ptInFamily(pt, rectP, align, iconFamilyFromSuite(suite)));
        }
        case 0x10: { // RectInIconID(testRect, iconRect, align, iconID) -> Boolean (12B)
            int16_t id     = static_cast<int16_t>(cpu_.pop16());
            int16_t align  = static_cast<int16_t>(cpu_.pop16());
            uint32_t rectP = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t testP = cpu_.pop32() & 0x00FFFFFFu;
            return resultBool(rectInFamily(testP, rectP, align, iconFamilyFromID(id)));
        }
        case 0x11: { // RectInIconSuite(testRect, iconRect, align, theIconSuite) -> Boolean (14B)
            uint32_t suite = cpu_.pop32() & 0x00FFFFFFu;
            int16_t align  = static_cast<int16_t>(cpu_.pop16());
            uint32_t rectP = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t testP = cpu_.pop32() & 0x00FFFFFFu;
            return resultBool(rectInFamily(testP, rectP, align, iconFamilyFromSuite(suite)));
        }
        case 0x13: { // IconIDToRgn(theRgn, iconRect, align, iconID) -> OSErr (12B)
            int16_t id     = static_cast<int16_t>(cpu_.pop16());
            int16_t align  = static_cast<int16_t>(cpu_.pop16());
            uint32_t rectP = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t rgn   = cpu_.pop32();
            return result16(familyToRgn(rgn, rectP, align, iconFamilyFromID(id)));
        }
        case 0x14: { // IconSuiteToRgn(theRgn, iconRect, align, theIconSuite) -> OSErr (14B)
            uint32_t suite = cpu_.pop32() & 0x00FFFFFFu;
            int16_t align  = static_cast<int16_t>(cpu_.pop16());
            uint32_t rectP = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t rgn   = cpu_.pop32();
            return result16(familyToRgn(rgn, rectP, align, iconFamilyFromSuite(suite)));
        }
        case 0x16: { // SetSuiteLabel(theSuite, theLabel) -> OSErr (6B)
            int16_t label  = static_cast<int16_t>(cpu_.pop16());
            uint32_t suite = cpu_.pop32() & 0x00FFFFFFu;
            auto it = iconSuites_.find(suite);
            if (it == iconSuites_.end() || label < 0 || label > 7) return result16(kParamErr);
            it->second.label = label;
            return result16(0);
        }
        case 0x17: { // GetSuiteLabel(theSuite) -> short (4B)
            uint32_t suite = cpu_.pop32() & 0x00FFFFFFu;
            return result16(suiteLabel(suite));
        }
        case 0x1D:   // PlotIconHandle(theRect, align, transform, theIcon: 'ICON' or 'ICN#') -> OSErr (12B)
        case 0x1E: { // PlotSICNHandle(theRect, align, transform, theSICN) -> OSErr (12B)
            uint32_t iconH    = cpu_.pop32() & 0x00FFFFFFu;
            int16_t transform = static_cast<int16_t>(cpu_.pop16());
            int16_t align     = static_cast<int16_t>(cpu_.pop16());
            uint32_t rectP    = cpu_.pop32() & 0x00FFFFFFu;
            IconFamilyBytes fam = (sel == 0x1D) ? handleFamily(iconH, fourCC("ICN#"), 128)
                                                : handleFamily(iconH, fourCC("ics#"), 32);
            if (fam.empty() || !rectP) return result16(kParamErr);
            return result16(plotIconFamily(mem_.readRect(rectP), align, transform, fam, 0) ? 0 : kNoMaskFoundErr);
        }
        case 0x1F: { // PlotCIconHandle(theRect, align, transform, theCIcon) -> OSErr (12B)
            uint32_t iconH    = cpu_.pop32() & 0x00FFFFFFu;
            int16_t transform = static_cast<int16_t>(cpu_.pop16());
            int16_t align     = static_cast<int16_t>(cpu_.pop16());
            uint32_t rectP    = cpu_.pop32() & 0x00FFFFFFu;
            if (!iconH || !rectP) return result16(kParamErr);
            MacRect r = mem_.readRect(rectP);
            int size = 32;
            if (uint32_t cp = mem_.derefHandle(iconH); cp && cp + 16u <= RAM_SIZE) {
                MacRect b = mem_.readRect(cp + 6); // iconPMap.bounds
                if (b.width() > 0 && b.width() <= 256) size = b.width();
            }
            MacRect dst = (align & 0x0F) ? alignIconRect(r, align, size) : r;
            syncQuickDrawFromPort(currentPort_);
            colorQD_.plotCIcon(currentPort_, dst, iconH);
            if (transform & 0x4000) qd_.invertRect(dst);
            iconPlotCount_++;
            return result16(0);
        }
        default: {
            if (paramBytes > 0) cpu_.a[7] += paramBytes;
            return result16(kParamErr);
        }
    }
}

bool Toolbox::handleScriptUtil() {
    // _ScriptUtil (0xA8B5): 32-bit selector popped from stack;
    // bits 16..21 = legacy paramBytes, bit 30 (0x40000000) = extra explicit ScriptCode(2) on stack!
    uint32_t sel = cpu_.pop32();
    uint32_t paramBytes = (sel >> 16) & 0x3Fu;
    bool hasExplicitScript = (sel & 0x40000000u) != 0;
    uint16_t verb = static_cast<uint16_t>(sel & 0xFFFFu);

    auto fontToScript = [](int16_t fontNum) -> int16_t {
        if (fontNum < 16384) return 0; // smRoman
        return static_cast<int16_t>(((fontNum - 16384) / 512) + 1);
    };

    if (verb == 0x0000u && paramBytes == 0) { // FontScript() -> int16(2)
        syncQuickDrawFromPort(currentPort_);
        mem_.write16(cpu_.a[7], static_cast<uint16_t>(fontToScript(qd_.state().txFont)));
        return true;
    }
    if (verb == 0x0002u && paramBytes == 0) { // IntlScript() -> int16(2)
        mem_.write16(cpu_.a[7], 0); // smRoman
        return true;
    }
    if (verb == 0x0004u && paramBytes == 2) { // KeyScript(code:2) -> void
        int16_t code = static_cast<int16_t>(cpu_.pop16());
        if (code >= 0) smKeyScript_ = code;
        return true;
    }
    if (verb == 0x0006u && paramBytes == 2) { // FontToScript(fontNumber:2) -> int16(2)
        int16_t fontNum = static_cast<int16_t>(cpu_.pop16());
        mem_.write16(cpu_.a[7], static_cast<uint16_t>(fontToScript(fontNum)));
        return true;
    }
    if (verb == 0x0008u && paramBytes == 2) { // GetScriptManagerVariable(selector:2) / GetEnvirons -> long(4)
        int16_t varSel = static_cast<int16_t>(cpu_.pop16());
        int32_t val = 0;
        switch (varSel) {
            case 0:  val = 0x0755; break;        // smVersion (System 7.5.5)
            case 2:  val = 0; break;             // smMunged
            case 4:  val = 1; break;             // smEnabled (1 script enabled: Roman)
            case 6:  val = 0; break;             // smBidirect (false)
            case 8:  val = smFontForce_; break;  // smFontForce
            case 10: val = smIntlForce_; break;  // smIntlForce
            case 12: val = 0; break;             // smForced
            case 14: val = 0; break;             // smDefault (smRoman)
            case 18: val = 0; break;             // smSysScript (smRoman)
            case 20: val = 0; break;             // smLastScript
            case 22: val = smKeyScript_; break;  // smKeyScript
            case 24: val = MacVFS::SYS_RES_REFNUM; break; // smSysRef
            case 34: val = 0x00001000; break;    // smCharPortion (0.1 Fixed)
            case 36: val = 0; break;             // smDoubleByte (false)
            case 40: val = 0; break;             // smRegionCode (verUS)
            default: val = 0; break;
        }
        mem_.write32(cpu_.a[7], static_cast<uint32_t>(val));
        return true;
    }
    if (verb == 0x000Au && paramBytes == 6) { // SetScriptManagerVariable(selector:2, param:4) -> OSErr(2)
        int32_t param = static_cast<int32_t>(cpu_.pop32());
        int16_t varSel = static_cast<int16_t>(cpu_.pop16());
        if (varSel == 8)       smFontForce_ = param ? -1 : 0;
        else if (varSel == 10) smIntlForce_ = param ? -1 : 0;
        else if (varSel == 22) smKeyScript_ = param;
        mem_.write16(cpu_.a[7], 0);
        return true;
    }
    if (verb == 0x000Cu && paramBytes == 4) { // GetScriptVariable(script:2, selector:2) / GetScript -> long(4)
        int16_t varSel = static_cast<int16_t>(cpu_.pop16());
        int16_t script = static_cast<int16_t>(cpu_.pop16());
        int16_t effScript = (script < 0) ? 0 : script; // smSystemScript(-1)/smCurrentScript(-2)/smKeyScript(-3) -> smRoman(0)
        int32_t val = 0;
        switch (varSel) {
            case 0:  val = 0x0755; break;                        // smScriptVersion
            case 2:  val = 0; break;                             // smScriptMunged
            case 4:  val = (effScript == 0) ? 1 : 0; break;      // smScriptEnabled
            case 6:  val = 0; break;                             // smScriptRight (LTR)
            case 8:  val = 0; break;                             // smScriptJust (left)
            case 10: val = 0; break;                             // smScriptRedraw (char)
            case 12: val = FONT_CHICAGO; break;                  // smScriptSysFond (0 = Chicago)
            case 14: val = FONT_GENEVA; break;                   // smScriptAppFond (3 = Geneva)
            case 28: val = 0; break;                             // smScriptLang (langEnglish)
            case 78: val = (FONT_MONACO << 16) | 9; break;       // smScriptMonoFondSize
            case 82: val = (FONT_GENEVA << 16) | 9; break;       // smScriptSmallFondSize
            case 84: val = (FONT_CHICAGO << 16) | 12; break;     // smScriptSysFondSize
            case 86: val = (FONT_GENEVA << 16) | 12; break;      // smScriptAppFondSize
            case 88: val = (FONT_GENEVA << 16) | 9; break;       // smScriptHelpFondSize
            case 90: val = 0x7F; break;                          // smScriptValidStyles
            case 92: val = 0x02; break;                          // smScriptAliasStyle (italic)
            default: val = 0; break;
        }
        mem_.write32(cpu_.a[7], static_cast<uint32_t>(val));
        return true;
    }
    if (verb == 0x000Eu && paramBytes == 8) { // SetScriptVariable(script:2, selector:2, param:4) -> OSErr(2)
        cpu_.pop32(); // param
        cpu_.pop16(); // varSel
        cpu_.pop16(); // script
        mem_.write16(cpu_.a[7], 0);
        return true;
    }
    if (verb == 0x0010u && (paramBytes == 6 || paramBytes == 8)) {
        // CharByte(textBuf:4, textOffset:2) [0x82060010] OR
        // CharacterByteType(textBuf:4, textOffset:2, script:2) [0xC2060010 / 0x82080010] -> int16(2)
        if (hasExplicitScript || paramBytes == 8) cpu_.pop16(); // script
        cpu_.pop16(); // textOffset
        cpu_.pop32(); // textBuf
        mem_.write16(cpu_.a[7], 0); // smSingleByte (0) for Roman single-byte script
        return true;
    }
    if (verb == 0x0012u && (paramBytes == 6 || paramBytes == 8)) {
        // CharType(textBuf:4, textOffset:2) [0x82060012] OR
        // CharacterType(textBuf:4, textOffset:2, script:2) [0xC2060012 / 0x82080012] -> int16(2)
        if (hasExplicitScript || paramBytes == 8) cpu_.pop16(); // script
        int16_t textOffset = static_cast<int16_t>(cpu_.pop16());
        uint32_t textBuf   = cpu_.pop32() & 0x00FFFFFFu;
        uint8_t ch = 0;
        if (textBuf && textOffset >= 0 && textBuf + static_cast<uint32_t>(textOffset) < RAM_SIZE) {
            ch = mem_.read8(textBuf + static_cast<uint32_t>(textOffset));
        }
        uint16_t ctype = 0; // smCharPunct(0) | smPunctNormal(0)
        if (ch >= 'A' && ch <= 'Z') {
            ctype = 0x2001u; // smCharUpper(0x2000) | smCharAscii(0x0001)
        } else if (ch >= 'a' && ch <= 'z') {
            ctype = 0x0001u; // smCharLower(0x0000) | smCharAscii(0x0001)
        } else if (ch >= '0' && ch <= '9') {
            ctype = 0x0100u; // smPunctNumber(0x0100) | smCharPunct(0x0000)
        } else if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == 0xCAu) {
            ctype = 0x0300u; // smPunctBlank(0x0300) | smCharPunct(0x0000)
        } else if ((ch >= 0x80u && ch <= 0x86u) || (ch >= 0xCBu && ch <= 0xCEu) ||
                   (ch >= 0xE5u && ch <= 0xEFu) || (ch >= 0xF1u && ch <= 0xF4u)) {
            ctype = 0x2007u; // smCharUpper(0x2000) | smCharEuro(0x0007)
        } else if ((ch >= 0x87u && ch <= 0x9Fu) || ch == 0xBEu || ch == 0xCFu) {
            ctype = 0x0007u; // smCharLower(0x0000) | smCharEuro(0x0007)
        } else if (ch == '$' || ch == '+' || ch == '<' || ch == '=' || ch == '>' ||
                   ch == '^' || ch == '`' || ch == '|' || ch == '~' || (ch >= 0xA0u && ch <= 0xBFu)) {
            ctype = 0x0200u; // smPunctSymbol(0x0200) | smCharPunct(0x0000)
        }
        mem_.write16(cpu_.a[7], ctype);
        return true;
    }
    if (verb == 0x0018u && (paramBytes == 14 || paramBytes == 16)) {
        // Transliterate(srcHandle:4, dstHandle:4, target:2, srcMask:4) [0x820E0018] OR
        // TransliterateText(srcHandle:4, dstHandle:4, target:2, srcMask:4, script:2) [0xC20E0018 / 0x82100018] -> OSErr(2)
        if (hasExplicitScript || paramBytes == 16) cpu_.pop16(); // script
        uint32_t srcMask = cpu_.pop32();
        uint16_t target  = cpu_.pop16();
        uint32_t dstH    = cpu_.pop32() & 0x00FFFFFFu;
        uint32_t srcH    = cpu_.pop32() & 0x00FFFFFFu;
        if (!srcH || !dstH) {
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(MacVFS::paramErr));
            return true;
        }
        uint32_t sz = mem_.getHandleSize(srcH);
        uint32_t sp = mem_.derefHandle(srcH);
        std::vector<uint8_t> data(sz);
        if (sp && sz > 0) mem_.readBytes(sp, data.data(), sz);
        bool maskAscii = (srcMask == 0u) || ((srcMask & 0x0001u) != 0u) || (srcMask == 0xFFFFFFFFu);
        bool toUpper = (target & 0x8000u) != 0u; // smTransUpper
        bool toLower = (target & 0x4000u) != 0u; // smTransLower
        if (maskAscii && (toUpper || toLower)) {
            static constexpr uint8_t kUpperMac[] = {0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86};
            static constexpr uint8_t kLowerMac[] = {0x8A, 0x8C, 0x8D, 0x8E, 0x96, 0x9A, 0x9F};
            for (uint8_t& ch : data) {
                if (toUpper) {
                    if (ch >= 'a' && ch <= 'z') ch = static_cast<uint8_t>(ch - 32);
                    else {
                        for (size_t k = 0; k < sizeof(kLowerMac); ++k) {
                            if (ch == kLowerMac[k]) { ch = kUpperMac[k]; break; }
                        }
                    }
                } else if (toLower) {
                    if (ch >= 'A' && ch <= 'Z') ch = static_cast<uint8_t>(ch + 32);
                    else {
                        for (size_t k = 0; k < sizeof(kUpperMac); ++k) {
                            if (ch == kUpperMac[k]) { ch = kLowerMac[k]; break; }
                        }
                    }
                }
            }
        }
        if (!mem_.setHandleSize(dstH, sz)) {
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(-108));
            return true;
        }
        uint32_t dp = mem_.derefHandle(dstH);
        if (dp && sz > 0) mem_.writeBytes(dp, data.data(), sz);
        mem_.write16(cpu_.a[7], 0);
        return true;
    }

    if (sel == 0x821CFFFEu) {
        // StyledLineBreak(textPtr:4, textLen:4, textStart:4, textEnd:4, flags:4, VAR textWidth:Fixed, VAR textOffset:4)
        //   -> StyledLineBreakCode (smBreakWord 0 / smBreakChar 1 / smBreakOverflow 2) in the high byte
        // textOffset input != 0 means this is the first style run on the line (must break somewhere inside it).
        uint32_t offPtr = cpu_.pop32() & 0x00FFFFFFu;
        uint32_t widPtr = cpu_.pop32() & 0x00FFFFFFu;
        cpu_.pop32(); // flags
        int32_t textEnd = static_cast<int32_t>(cpu_.pop32());
        int32_t textStart = static_cast<int32_t>(cpu_.pop32());
        int32_t textLen = static_cast<int32_t>(cpu_.pop32());
        uint32_t textPtr = cpu_.pop32() & 0x00FFFFFFu;
        syncQuickDrawFromPort(currentPort_);
        const auto& st = qd_.state();
        bool firstRun = offPtr ? (mem_.read32(offPtr) != 0) : true;
        int32_t widFix = widPtr ? static_cast<int32_t>(mem_.read32(widPtr)) : (512 << 16);
        double maxW = widFix / 65536.0;
        int32_t start = std::max<int32_t>(0, textStart);
        int32_t endOff = std::min(textLen, textEnd);
        double cur = 0.0;
        int32_t lastBreak = -1;
        int32_t breakOff = endOff;
        uint8_t breakCode = 2; // smBreakOverflow (whole run fits)
        for (int32_t i = start; i < endOff; ++i) {
            uint8_t ch = (textPtr && textPtr + static_cast<uint32_t>(i) < RAM_SIZE) ? mem_.read8(textPtr + static_cast<uint32_t>(i)) : 0;
            if (ch == '\r') { breakOff = i + 1; breakCode = 0; break; } // smBreakWord after CR
            double cw = measureCharWidth(st.txFont, st.txSize, st.txFace, ch);
            if (ch != ' ' && cur + cw > maxW) { // trailing blanks may hang past the margin
                if (lastBreak > start) { breakOff = lastBreak; breakCode = 0; }
                else if (firstRun) { breakOff = (i > start) ? i : i + 1; breakCode = 1; } // smBreakChar
                else { breakOff = start; breakCode = 0; } // nothing fits: break before this run
                break;
            }
            cur += cw;
            if (ch == ' ') lastBreak = i + 1;
        }
        if (offPtr) mem_.write32(offPtr, static_cast<uint32_t>(breakOff));
        if (widPtr && breakCode == 2) {
            mem_.write32(widPtr, static_cast<uint32_t>(widFix - static_cast<int32_t>(std::lround(cur * 65536.0))));
        }
        mem_.write16(cpu_.a[7], static_cast<uint16_t>(breakCode) << 8);
        return true;
    }
    if (sel == 0x84080028u) {
        // VisibleLength(textPtr:4, textLength:4) -> long(4)
        int32_t len = static_cast<int32_t>(cpu_.pop32());
        uint32_t ptr = cpu_.pop32();
        while (len > 0 && ptr) {
            uint8_t ch = mem_.read8(ptr + static_cast<uint32_t>(len - 1));
            if (ch == ' ' || ch == '\r' || ch == '\n') len--;
            else break;
        }
        mem_.write32(cpu_.a[7], static_cast<uint32_t>(std::max<int32_t>(0, len)));
        return true;
    }
    if (sel == 0x8008001Eu || sel == 0x80160032u) {
        // DrawJust(textPtr:4, textLength:2, slop:2) OR
        // DrawJustified(textPtr:4, textLength:4, slop:Fixed(4), styleRunPos:2, numer:4, denom:4)
        int32_t slopPx = 0;
        int32_t len = 0;
        uint32_t ptr = 0;
        if (sel == 0x8008001Eu) {
            slopPx = static_cast<int16_t>(cpu_.pop16());
            len    = static_cast<int16_t>(cpu_.pop16());
            ptr    = cpu_.pop32() & 0x00FFFFFFu;
        } else {
            cpu_.pop32(); // denom
            cpu_.pop32(); // numer
            cpu_.pop16(); // styleRunPosition
            int32_t slopFix = static_cast<int32_t>(cpu_.pop32());
            slopPx = (slopFix + 0x8000) >> 16;
            len    = static_cast<int32_t>(cpu_.pop32());
            ptr    = cpu_.pop32() & 0x00FFFFFFu;
        }
        syncQuickDrawFromPort(currentPort_);
        if (ptr && len > 0) {
            int spaceCount = 0;
            for (int32_t i = 0; i < len; ++i) {
                if (mem_.read8(ptr + static_cast<uint32_t>(i)) == ' ') spaceCount++;
            }
            int32_t remSlop = slopPx;
            int remSpaces = spaceCount;
            for (int32_t i = 0; i < len; ++i) {
                uint8_t ch = mem_.read8(ptr + static_cast<uint32_t>(i));
                int16_t baseX = qd_.state().penLoc.h;
                int adv = measureCharWidth(qd_.state().txFont, qd_.state().txSize, qd_.state().txFace, ch);
                qd_.drawChar(ch);
                int extra = 0;
                if (ch == ' ' && remSpaces > 0) {
                    extra = remSlop / remSpaces;
                    remSlop -= extra;
                    remSpaces--;
                }
                qd_.state().penLoc.h = static_cast<int16_t>(baseX + adv + extra);
            }
            if (spaceCount == 0 && slopPx != 0) {
                qd_.state().penLoc.h = static_cast<int16_t>(qd_.state().penLoc.h + slopPx);
            }
        }
        syncPortFromQuickDraw(currentPort_);
        return true;
    }
    if (sel == 0x800C0020u || sel == 0x801A0034u) {
        // MeasureJust(textPtr:4, textLength:2, slop:2, charLocs:4) OR
        // MeasureJustified(textPtr:4, textLength:4, slop:Fixed(4), charLocs:4, styleRunPos:2, numer:4, denom:4)
        int32_t slopPx = 0;
        int32_t len = 0;
        uint32_t ptr = 0;
        uint32_t locsPtr = 0;
        if (sel == 0x800C0020u) {
            locsPtr = cpu_.pop32() & 0x00FFFFFFu;
            slopPx  = static_cast<int16_t>(cpu_.pop16());
            len     = static_cast<int16_t>(cpu_.pop16());
            ptr     = cpu_.pop32() & 0x00FFFFFFu;
        } else {
            cpu_.pop32(); // denom
            cpu_.pop32(); // numer
            cpu_.pop16(); // styleRunPosition
            locsPtr = cpu_.pop32() & 0x00FFFFFFu;
            int32_t slopFix = static_cast<int32_t>(cpu_.pop32());
            slopPx = (slopFix + 0x8000) >> 16;
            len    = static_cast<int32_t>(cpu_.pop32());
            ptr    = cpu_.pop32() & 0x00FFFFFFu;
        }
        syncQuickDrawFromPort(currentPort_);
        if (locsPtr && len >= 0) {
            int spaceCount = 0;
            for (int32_t i = 0; i < len && ptr; ++i) {
                if (mem_.read8(ptr + static_cast<uint32_t>(i)) == ' ') spaceCount++;
            }
            int32_t remSlop = slopPx;
            int remSpaces = spaceCount;
            int32_t cur = 0;
            mem_.write16(locsPtr, 0);
            for (int32_t i = 0; i < len; ++i) {
                uint8_t ch = ptr ? mem_.read8(ptr + static_cast<uint32_t>(i)) : 0;
                cur += measureCharWidth(qd_.state().txFont, qd_.state().txSize, qd_.state().txFace, ch);
                if (ch == ' ' && remSpaces > 0) {
                    int extra = remSlop / remSpaces;
                    cur += extra;
                    remSlop -= extra;
                    remSpaces--;
                }
                mem_.write16(locsPtr + static_cast<uint32_t>((i + 1) * 2),
                             static_cast<uint16_t>(std::clamp<int32_t>(cur, 0, 32767)));
            }
        }
        return true;
    }
    // --- Shared text-measurement helpers (current port font / size / face) ---
    auto readText = [&](uint32_t ptr, int32_t len) {
        std::vector<uint8_t> t;
        ptr &= 0x00FFFFFFu;
        if (ptr && len > 0 && len <= 0x7FFF && ptr + static_cast<uint32_t>(len) <= RAM_SIZE) {
            t.resize(static_cast<size_t>(len));
            mem_.readBytes(ptr, t.data(), t.size());
        }
        return t;
    };
    auto charW = [&](uint8_t ch) -> int {
        const auto& st = qd_.state();
        return measureCharWidth(st.txFont, st.txSize, st.txFace, ch);
    };
    auto textW = [&](const std::vector<uint8_t>& t, size_t a, size_t b) -> int {
        int w = 0;
        for (size_t i = a; i < b && i < t.size(); ++i) w += charW(t[i]);
        return w;
    };
    // Justified caret positions (slop distributed across spaces), scaled by numer.h / denom.h
    auto caretPositions = [&](const std::vector<uint8_t>& t, double slopPx, double scale) {
        std::vector<double> pos(t.size() + 1, 0.0);
        int spaces = 0;
        for (uint8_t ch : t) if (ch == ' ') spaces++;
        double perSpace = spaces ? slopPx / spaces : 0.0;
        for (size_t i = 0; i < t.size(); ++i) {
            double w = charW(t[i]) * scale;
            if (t[i] == ' ') w += perSpace;
            pos[i + 1] = pos[i] + w;
        }
        if (!spaces && slopPx != 0.0 && !t.empty()) pos.back() += slopPx;
        return pos;
    };
    auto scaleOf = [](uint32_t numer, uint32_t denom) -> double {
        int nh = static_cast<int16_t>(numer & 0xFFFFu), dh = static_cast<int16_t>(denom & 0xFFFFu);
        return (nh > 0 && dh > 0) ? static_cast<double>(nh) / dh : 1.0;
    };
    // pixel -> (offset, leadingEdge, widthRemaining) per Inside Macintosh: Text
    auto pixelToChar = [&](const std::vector<uint8_t>& t, double slopPx, double pixel, double scale,
                           bool& leadingEdge, double& widthRemaining) -> int {
        std::vector<double> pos = caretPositions(t, slopPx, scale);
        double total = pos.back();
        widthRemaining = -1.0;
        if (pixel >= total) {
            leadingEdge = true;
            widthRemaining = pixel - total;
            return static_cast<int>(t.size());
        }
        if (pixel < 0.0) { leadingEdge = true; return 0; }
        for (size_t i = 0; i < t.size(); ++i) {
            if (pixel < pos[i + 1]) {
                double mid = (pos[i] + pos[i + 1]) / 2.0;
                if (pixel < mid) { leadingEdge = true; return static_cast<int>(i); }
                leadingEdge = false;
                return static_cast<int>(i + 1);
            }
        }
        leadingEdge = true;
        return static_cast<int>(t.size());
    };
    // TruncString / TruncText core: MacRoman ellipsis (0xC9) at end (truncEnd) or middle (truncMiddle 0x4000)
    auto truncateText = [&](std::vector<uint8_t>& t, int width, int16_t where) -> int16_t {
        if (textW(t, 0, t.size()) <= width) return 0; // notTruncated
        const uint8_t kEllipsis = 0xC9;
        int ell = charW(kEllipsis);
        size_t n = t.size();
        if (width < ell) { t.clear(); return 1; }
        if ((where & 0x4000) != 0) {
            for (size_t k = n; k-- > 0;) {
                size_t left = (k + 1) / 2, right = k / 2;
                if (textW(t, 0, left) + ell + textW(t, n - right, n) <= width) {
                    std::vector<uint8_t> out(t.begin(), t.begin() + static_cast<ptrdiff_t>(left));
                    out.push_back(kEllipsis);
                    out.insert(out.end(), t.end() - static_cast<ptrdiff_t>(right), t.end());
                    t = std::move(out);
                    return 1;
                }
            }
        } else {
            for (size_t k = n; k-- > 0;) {
                if (textW(t, 0, k) + ell <= width) {
                    t.resize(k);
                    t.push_back(kEllipsis);
                    return 1;
                }
            }
        }
        t.assign(1, kEllipsis);
        return 1; // truncated
    };

    if (sel == 0x8208FFE0u) {
        // TruncString(width:2, VAR theString:Str255, truncWhere:2) -> TruncCode(2)
        int16_t where   = static_cast<int16_t>(cpu_.pop16());
        uint32_t strPtr = cpu_.pop32() & 0x00FFFFFFu;
        int16_t width   = static_cast<int16_t>(cpu_.pop16());
        if (!strPtr || strPtr + 1u > RAM_SIZE) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(-1)); return true; }
        syncQuickDrawFromPort(currentPort_);
        std::vector<uint8_t> t = readText(strPtr + 1, mem_.read8(strPtr));
        int16_t rc = truncateText(t, width, where);
        if (rc == 1) {
            mem_.write8(strPtr, static_cast<uint8_t>(t.size()));
            if (!t.empty()) mem_.writeBytes(strPtr + 1, t.data(), t.size());
        }
        mem_.write16(cpu_.a[7], static_cast<uint16_t>(rc));
        return true;
    }
    if (sel == 0x820CFFDEu) {
        // TruncText(width:2, textPtr:4, VAR length:2, truncWhere:2) -> TruncCode(2)
        int16_t where    = static_cast<int16_t>(cpu_.pop16());
        uint32_t lenPtr  = cpu_.pop32() & 0x00FFFFFFu;
        uint32_t textPtr = cpu_.pop32() & 0x00FFFFFFu;
        int16_t width    = static_cast<int16_t>(cpu_.pop16());
        if (!lenPtr || !textPtr) { mem_.write16(cpu_.a[7], static_cast<uint16_t>(-1)); return true; }
        syncQuickDrawFromPort(currentPort_);
        std::vector<uint8_t> t = readText(textPtr, static_cast<int16_t>(mem_.read16(lenPtr)));
        int16_t rc = truncateText(t, width, where);
        if (rc == 1) {
            mem_.write16(lenPtr, static_cast<uint16_t>(t.size()));
            if (!t.empty()) mem_.writeBytes(textPtr, t.data(), t.size());
        }
        mem_.write16(cpu_.a[7], static_cast<uint16_t>(rc));
        return true;
    }
    if (sel == 0x8222002Eu) {
        // PixelToChar(textBuf:4, textLength:4, slop:Fixed, pixelWidth:Fixed, VAR leadingEdge:4,
        //             VAR widthRemaining:4, styleRunPosition:2, numer:Point, denom:Point) -> short(2)
        uint32_t denom    = cpu_.pop32();
        uint32_t numer    = cpu_.pop32();
        cpu_.pop16(); // styleRunPosition
        uint32_t remPtr   = cpu_.pop32() & 0x00FFFFFFu;
        uint32_t edgePtr  = cpu_.pop32() & 0x00FFFFFFu;
        int32_t pixFix    = static_cast<int32_t>(cpu_.pop32());
        int32_t slopFix   = static_cast<int32_t>(cpu_.pop32());
        int32_t len       = static_cast<int32_t>(cpu_.pop32());
        uint32_t textBuf  = cpu_.pop32();
        syncQuickDrawFromPort(currentPort_);
        std::vector<uint8_t> t = readText(textBuf, len);
        bool leading = true;
        double rem = -1.0;
        int off = pixelToChar(t, slopFix / 65536.0, pixFix / 65536.0, scaleOf(numer, denom), leading, rem);
        if (edgePtr) mem_.write8(edgePtr, leading ? 1 : 0);
        if (remPtr) mem_.write32(remPtr, static_cast<uint32_t>(static_cast<int32_t>(std::lround(rem * 65536.0))));
        mem_.write16(cpu_.a[7], static_cast<uint16_t>(off));
        return true;
    }
    if (sel == 0x821C0030u) {
        // CharToPixel(textBuf:4, textLength:4, slop:Fixed, offset:4, direction:2, styleRunPosition:2,
        //             numer:Point, denom:Point) -> short(2)
        uint32_t denom   = cpu_.pop32();
        uint32_t numer   = cpu_.pop32();
        cpu_.pop16(); // styleRunPosition
        cpu_.pop16(); // direction (left-to-right Roman)
        int32_t offset   = static_cast<int32_t>(cpu_.pop32());
        int32_t slopFix  = static_cast<int32_t>(cpu_.pop32());
        int32_t len      = static_cast<int32_t>(cpu_.pop32());
        uint32_t textBuf = cpu_.pop32();
        syncQuickDrawFromPort(currentPort_);
        std::vector<uint8_t> t = readText(textBuf, len);
        std::vector<double> pos = caretPositions(t, slopFix / 65536.0, scaleOf(numer, denom));
        size_t idx = static_cast<size_t>(std::clamp<int32_t>(offset, 0, static_cast<int32_t>(t.size())));
        mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(std::lround(pos[idx]))));
        return true;
    }
    if (sel == 0x820E0014u) {
        // Pixel2Char(textBuf:4, textLen:2, slop:2, pixelWidth:2, VAR leadingEdge:4) -> short(2)
        uint32_t edgePtr = cpu_.pop32() & 0x00FFFFFFu;
        int16_t pixel    = static_cast<int16_t>(cpu_.pop16());
        int16_t slop     = static_cast<int16_t>(cpu_.pop16());
        int16_t len      = static_cast<int16_t>(cpu_.pop16());
        uint32_t textBuf = cpu_.pop32();
        syncQuickDrawFromPort(currentPort_);
        std::vector<uint8_t> t = readText(textBuf, len);
        bool leading = true;
        double rem = -1.0;
        int off = pixelToChar(t, slop, pixel, 1.0, leading, rem);
        if (edgePtr) mem_.write8(edgePtr, leading ? 1 : 0);
        mem_.write16(cpu_.a[7], static_cast<uint16_t>(off));
        return true;
    }
    if (sel == 0x820C0016u) {
        // Char2Pixel(textBuf:4, textLen:2, slop:2, offset:2, direction:2) -> short(2)
        cpu_.pop16(); // direction
        int16_t offset   = static_cast<int16_t>(cpu_.pop16());
        int16_t slop     = static_cast<int16_t>(cpu_.pop16());
        int16_t len      = static_cast<int16_t>(cpu_.pop16());
        uint32_t textBuf = cpu_.pop32();
        syncQuickDrawFromPort(currentPort_);
        std::vector<uint8_t> t = readText(textBuf, len);
        std::vector<double> pos = caretPositions(t, slop, 1.0);
        size_t idx = static_cast<size_t>(std::clamp<int>(offset, 0, static_cast<int>(t.size())));
        mem_.write16(cpu_.a[7], static_cast<uint16_t>(static_cast<int16_t>(std::lround(pos[idx]))));
        return true;
    }
    if (sel == 0x8012001Au || sel == 0xC012001Au || sel == 0x8012FFE2u) {
        // FindWord / FindWordBreaks / NFindWord(textPtr:4, textLength:2, offset:2, leadingEdge:2,
        //                                        breaks:4, VAR offsets:OffsetTable[, script:2])
        if (hasExplicitScript) cpu_.pop16(); // script
        uint32_t offsPtr = cpu_.pop32() & 0x00FFFFFFu;
        cpu_.pop32(); // breaks (NIL = default Roman word-break table)
        bool leading     = (cpu_.pop16() & 0xFF00u) != 0;
        int16_t offset   = static_cast<int16_t>(cpu_.pop16());
        int16_t len      = static_cast<int16_t>(cpu_.pop16());
        uint32_t textPtr = cpu_.pop32();
        std::vector<uint8_t> t = readText(textPtr, len);
        auto cls = [](uint8_t ch) -> int {
            if (std::isalnum(ch) || ch == '_' || (ch >= 0x80u && ch <= 0x9Fu) || ch == 0xA7u ||
                (ch >= 0xAEu && ch <= 0xAFu) || (ch >= 0xBEu && ch <= 0xBFu) || (ch >= 0xCBu && ch <= 0xCFu) ||
                (ch >= 0xD8u && ch <= 0xD9u) || (ch >= 0xE5u && ch <= 0xEFu) || (ch >= 0xF1u && ch <= 0xF4u)) return 1; // word
            if (ch == ' ' || ch == '\t' || ch == 0xCAu) return 2; // blank run
            return 3; // punctuation / CR: single-character "word"
        };
        int n = static_cast<int>(t.size());
        int start = 0, end = 0;
        if (n > 0) {
            int at = leading ? offset : offset - 1;
            at = std::clamp(at, 0, n - 1);
            int c = cls(t[static_cast<size_t>(at)]);
            start = at;
            end = at + 1;
            if (c != 3) {
                while (start > 0 && cls(t[static_cast<size_t>(start - 1)]) == c) start--;
                while (end < n && cls(t[static_cast<size_t>(end)]) == c) end++;
            }
        }
        if (offsPtr && offsPtr + 12u <= RAM_SIZE) {
            mem_.write16(offsPtr + 0, static_cast<uint16_t>(start));
            mem_.write16(offsPtr + 2, static_cast<uint16_t>(end));
            for (uint32_t k = 4; k < 12; k += 2) mem_.write16(offsPtr + k, 0);
        }
        return true;
    }
    uint32_t totalPop = paramBytes + (hasExplicitScript ? 2u : 0u);
    if (totalPop > 0) cpu_.a[7] += totalPop;
    if ((sel & 0x84000000u) == 0x84000000u) mem_.write32(cpu_.a[7], 0);
    else if ((sel & 0x82000000u) == 0x82000000u) mem_.write16(cpu_.a[7], 0);
    return true;
}

void Toolbox::dispatchSoundCommand(uint32_t chan, uint32_t cmdPtr) {
    if (!audio_ || !cmdPtr) return;
    uint32_t chanAddr = chan & 0x00FFFFFFu;
    int chId = static_cast<int>(chanAddr);
    uint16_t cmd = mem_.read16(cmdPtr + 0) & 0x7FFFu;
    uint16_t param1 = mem_.read16(cmdPtr + 2);
    uint32_t param2 = mem_.read32(cmdPtr + 4);
    switch (cmd) {
        case 3: // quietCmd
        case 4: // flushCmd
            if (dbStream_.active && dbStream_.chan == chanAddr) dbStream_.active = false;
            audio_->stopChannel(chId);
            break;
        case 43: // ampCmd (param1 = 0..255)
            audio_->setChannelVolume(chId, std::min(1.0f, static_cast<float>(param1 & 0xFFu) / 255.0f));
            break;
        case 46: { // volumeCmd (param2 = right<<16 | left, 0..0x0100)
            uint16_t l = static_cast<uint16_t>(param2 & 0xFFFFu);
            uint16_t r = static_cast<uint16_t>((param2 >> 16) & 0xFFFFu);
            float v = (param2 != 0) ? (static_cast<float>(std::max(l, r)) / 256.0f)
                                    : (static_cast<float>(param1 & 0xFFu) / 255.0f);
            audio_->setChannelVolume(chId, std::min(1.0f, v));
            break;
        }
        case 80: // soundCmd
        case 81: { // bufferCmd: param2 points to a SoundHeader in emulated RAM
            uint32_t hdrAddr = param2 & 0x00FFFFFFu;
            if (hdrAddr && hdrAddr < RAM_SIZE) {
                uint32_t maxBytes = std::min<uint32_t>(RAM_SIZE - hdrAddr, 512u * 1024u);
                audio_->playSoundHeader(mem_.rawRam() + hdrAddr, maxBytes, chId);
            }
            break;
        }
        default:
            break;
    }
}

void Toolbox::invokeDoubleBackProc(uint32_t procAddr, uint32_t chan, uint32_t dbPtr) {
    procAddr &= 0x00FFFFFFu;
    if (!procAddr || !dbBackFinishTramp_ || dbBackDepth_ > 0 || cpu_.halted) return;

    uint32_t savedD[8], savedA[8];
    for (int i = 0; i < 8; ++i) { savedD[i] = cpu_.d[i]; savedA[i] = cpu_.a[i]; }
    uint32_t savedPC = cpu_.pc;
    uint16_t savedSR = cpu_.sr;
    bool savedYield = cpu_.yieldRequested;
    bool savedIdle = idleYieldFrame_;
    uint32_t savedTrampRet = trampolineReturnPC_;

    // Pascal calling convention: DoubleBack(chan: SndChannelPtr; doubleBufferPtr: SndDoubleBufferPtr)
    cpu_.push32(chan);
    cpu_.push32(dbPtr);
    cpu_.push32(dbBackFinishTramp_);
    cpu_.pc = procAddr;
    cpu_.yieldRequested = false;
    dbBackDepth_++;
    dbBackReturned_ = false;

    int budget = 500000;
    while (!dbBackReturned_ && !cpu_.halted && budget > 0) {
        int ran = cpu_.run(std::min(budget, 8192));
        budget -= ran;
        if (ran == 0) break;
    }

    dbBackDepth_--;
    for (int i = 0; i < 8; ++i) { cpu_.d[i] = savedD[i]; cpu_.a[i] = savedA[i]; }
    cpu_.pc = savedPC;
    cpu_.sr = savedSR;
    cpu_.yieldRequested = savedYield;
    idleYieldFrame_ = savedIdle;
    trampolineReturnPC_ = savedTrampRet;
}

void Toolbox::callUserItemProc(uint32_t procAddr, uint32_t dlgPtr, int16_t itemNo) {
    procAddr &= 0x00FFFFFFu;
    if (!procAddr || !userItemFinishTramp_ || userItemDepth_ > 0 || cpu_.halted) return;

    uint32_t savedD[8], savedA[8];
    for (int i = 0; i < 8; ++i) { savedD[i] = cpu_.d[i]; savedA[i] = cpu_.a[i]; }
    uint32_t savedPC = cpu_.pc;
    uint16_t savedSR = cpu_.sr;
    bool savedYield = cpu_.yieldRequested;
    bool savedIdle = idleYieldFrame_;
    uint32_t savedTrampRet = trampolineReturnPC_;
    uint32_t savedPort = currentPort_;

    currentPort_ = dlgPtr & 0x00FFFFFFu;
    if (qdGlobalsPtr_ && currentPort_) mem_.write32(qdGlobalsPtr_, currentPort_);
    if (currentPort_) syncQuickDrawFromPort(currentPort_);

    // Pascal calling convention: procedure UserItem(theWindow: WindowPtr; itemNo: Integer)
    cpu_.push32(dlgPtr);
    cpu_.push16(static_cast<uint16_t>(itemNo));
    cpu_.push32(userItemFinishTramp_);
    cpu_.pc = procAddr;
    cpu_.yieldRequested = false;
    userItemDepth_++;
    userItemReturned_ = false;

    int budget = 500000;
    while (!userItemReturned_ && !cpu_.halted && budget > 0) {
        int ran = cpu_.run(std::min(budget, 8192));
        budget -= ran;
        if (ran == 0) break;
    }

    userItemDepth_--;
    for (int i = 0; i < 8; ++i) { cpu_.d[i] = savedD[i]; cpu_.a[i] = savedA[i]; }
    cpu_.pc = savedPC;
    cpu_.sr = savedSR;
    cpu_.yieldRequested = savedYield;
    idleYieldFrame_ = savedIdle;
    trampolineReturnPC_ = savedTrampRet;
    currentPort_ = savedPort;
    if (qdGlobalsPtr_ && currentPort_) mem_.write32(qdGlobalsPtr_, currentPort_);
    if (currentPort_) syncQuickDrawFromPort(currentPort_);
}

bool Toolbox::callMenuDefProc(uint32_t procAddr, int16_t msg, uint32_t menuH,
                              uint32_t rectPtr, uint32_t hitPt, uint32_t whichItemPtr) {
    procAddr &= 0x00FFFFFFu;
    if (procAddr < 0x000400u || procAddr + 2u > RAM_SIZE || mem_.read16(procAddr) == 0 ||
        !mdefFinishTramp_ || mdefDepth_ > 0 || cpu_.halted) {
        return false;
    }
    if (cpu_.a[7] < 0x000800u || cpu_.a[7] > RAM_SIZE - 64u) {
        return false;
    }

    uint32_t savedD[8], savedA[8];
    for (int i = 0; i < 8; ++i) { savedD[i] = cpu_.d[i]; savedA[i] = cpu_.a[i]; }
    uint32_t savedPC = cpu_.pc;
    uint16_t savedSR = cpu_.sr;
    bool savedYield = cpu_.yieldRequested;
    bool savedIdle = idleYieldFrame_;
    bool savedHalted = cpu_.halted;
    std::string savedErr = cpu_.lastError;
    uint32_t savedTrampRet = trampolineReturnPC_;
    uint32_t savedPort = currentPort_;
    uint32_t savedCurrentA5 = mem_.read32(lm::CurrentA5);
    PortSurface savedSurf = qd_.targetSurface();
    GrafState savedQD = qd_.state();

    if (cpu_.a[5] == 0 && savedCurrentA5) cpu_.a[5] = savedCurrentA5;
    if (cpu_.a[5]) mem_.write32(lm::CurrentA5, cpu_.a[5]);

    // MDEF draws in screen coordinates (WMgrPort / screenPort)
    currentPort_ = screenPort_;
    if (qdGlobalsPtr_ && currentPort_) mem_.write32(qdGlobalsPtr_, currentPort_);
    if (currentPort_) syncQuickDrawFromPort(currentPort_);

    // Pascal calling convention:
    // procedure MyMenu(message: Integer; theMenu: MenuHandle; VAR menuRect: Rect; hitPt: Point; VAR whichItem: Integer)
    cpu_.push16(static_cast<uint16_t>(msg));
    cpu_.push32(menuH);
    cpu_.push32(rectPtr);
    cpu_.push32(hitPt);
    cpu_.push32(whichItemPtr);
    cpu_.push32(mdefFinishTramp_);
    cpu_.pc = procAddr;
    cpu_.yieldRequested = false;
    cpu_.lastError.clear();
    mdefDepth_++;
    mdefReturned_ = false;

    int budget = 500000;
    while (!mdefReturned_ && !cpu_.halted && budget > 0) {
        int ran = cpu_.run(std::min(budget, 8192));
        budget -= ran;
        if (ran == 0) break;
    }

    bool ok = mdefReturned_ && !cpu_.halted && cpu_.lastError.empty();
    mdefDepth_--;
    for (int i = 0; i < 8; ++i) { cpu_.d[i] = savedD[i]; cpu_.a[i] = savedA[i]; }
    cpu_.pc = savedPC;
    cpu_.sr = savedSR;
    cpu_.yieldRequested = savedYield;
    idleYieldFrame_ = savedIdle;
    cpu_.halted = savedHalted;
    cpu_.lastError = savedErr;
    trampolineReturnPC_ = savedTrampRet;
    mem_.write32(lm::CurrentA5, savedCurrentA5);
    currentPort_ = savedPort;
    if (qdGlobalsPtr_ && currentPort_) mem_.write32(qdGlobalsPtr_, currentPort_);
    qd_.setTargetSurface(savedSurf);
    qd_.state() = savedQD;
    if (currentPort_) syncQuickDrawFromPort(currentPort_);
    return ok;
}

void Toolbox::callControlActionProc(uint32_t procAddr, uint32_t ctrlHandle, int16_t partCode, bool noArgs) {
    procAddr &= 0x00FFFFFFu;
    if (!procAddr || !actionFinishTramp_ || actionDepth_ > 0 || cpu_.halted) return;

    uint32_t savedD[8], savedA[8];
    for (int i = 0; i < 8; ++i) { savedD[i] = cpu_.d[i]; savedA[i] = cpu_.a[i]; }
    uint32_t savedPC = cpu_.pc;
    uint16_t savedSR = cpu_.sr;
    bool savedYield = cpu_.yieldRequested;
    bool savedIdle = idleYieldFrame_;
    uint32_t savedTrampRet = trampolineReturnPC_;

    // Pascal calling convention:
    //   Normal parts: procedure MyAction(theControl: ControlHandle; partCode: Integer)
    //   Thumb (inThumb 129): procedure MyThumbAction (no args)
    if (!noArgs) {
        cpu_.push32(ctrlHandle);
        cpu_.push16(static_cast<uint16_t>(partCode));
    }
    cpu_.push32(actionFinishTramp_);
    cpu_.pc = procAddr;
    cpu_.yieldRequested = false;
    actionDepth_++;
    actionReturned_ = false;

    int budget = 500000;
    while (!actionReturned_ && !cpu_.halted && budget > 0) {
        int ran = cpu_.run(std::min(budget, 8192));
        budget -= ran;
        if (ran == 0) break;
    }

    actionDepth_--;
    for (int i = 0; i < 8; ++i) { cpu_.d[i] = savedD[i]; cpu_.a[i] = savedA[i]; }
    cpu_.pc = savedPC;
    cpu_.sr = savedSR;
    cpu_.yieldRequested = savedYield;
    idleYieldFrame_ = savedIdle;
    trampolineReturnPC_ = savedTrampRet;
}

void Toolbox::callTimeMgrProc(uint32_t procAddr, uint32_t tmTaskPtr) {
    procAddr &= 0x00FFFFFFu;
    if (!procAddr || !tmFinishTramp_ || tmDepth_ > 0 || cpu_.halted) return;

    uint32_t savedD[8], savedA[8];
    for (int i = 0; i < 8; ++i) { savedD[i] = cpu_.d[i]; savedA[i] = cpu_.a[i]; }
    uint32_t savedPC = cpu_.pc;
    uint16_t savedSR = cpu_.sr;
    bool savedYield = cpu_.yieldRequested;
    bool savedIdle = idleYieldFrame_;
    uint32_t savedTrampRet = trampolineReturnPC_;

    // Classic Mac OS Time Manager interrupt routine ABI: A1 = pointer to TMTask record, returns via RTS!
    cpu_.a[1] = tmTaskPtr & 0x00FFFFFFu;
    cpu_.push32(tmFinishTramp_);
    cpu_.pc = procAddr;
    cpu_.yieldRequested = false;
    tmDepth_++;
    tmReturned_ = false;

    int budget = 500000;
    while (!tmReturned_ && !cpu_.halted && budget > 0) {
        int ran = cpu_.run(std::min(budget, 8192));
        budget -= ran;
        if (ran == 0) break;
    }

    tmDepth_--;
    for (int i = 0; i < 8; ++i) { cpu_.d[i] = savedD[i]; cpu_.a[i] = savedA[i]; }
    cpu_.pc = savedPC;
    cpu_.sr = savedSR;
    cpu_.yieldRequested = savedYield;
    idleYieldFrame_ = savedIdle;
    trampolineReturnPC_ = savedTrampRet;
}

void Toolbox::pumpTimeManagerTasks() {
    if (tmTasks_.empty() || tmDepth_ > 0 || cpu_.halted) return;
    constexpr int64_t kFrameUs = 16667; // 1/60 sec in microseconds
    std::vector<uint32_t> due;
    for (auto& t : tmTasks_) {
        if (!t.active) continue;
        t.remainingUs -= kFrameUs;
        if (t.remainingUs <= 0) {
            t.active = false;
            uint16_t qType = mem_.read16(t.taskPtr + 4) & static_cast<uint16_t>(~0x8000u);
            mem_.write16(t.taskPtr + 4, qType);
            mem_.write32(t.taskPtr + 10, 0);
            due.push_back(t.taskPtr);
        } else {
            int32_t rem = t.primedInMicros
                ? static_cast<int32_t>(-t.remainingUs)
                : static_cast<int32_t>((t.remainingUs + 999) / 1000);
            mem_.write32(t.taskPtr + 10, static_cast<uint32_t>(rem));
        }
    }
    for (uint32_t taskPtr : due) {
        if (cpu_.halted || !appRunning_) break;
        uint32_t tmAddr = mem_.read32(taskPtr + 6) & 0x00FFFFFFu;
        if (tmAddr >= 0x000400u && tmAddr < RAM_SIZE) {
            callTimeMgrProc(tmAddr, taskPtr);
        }
    }
}

bool Toolbox::isInteractiveModal() const {
    if (stdFileMode_ == StdFileMode::Interactive) return true;
    if (stdFileMode_ == StdFileMode::Headless) return false;
    return static_cast<bool>(onGetClipboard);
}

void Toolbox::drawAlertBox(uint16_t trapOp, const MacRect& bounds, const std::vector<HLEDialogItem>& items) {
    PortSurface savedSurf = qd_.targetSurface();
    qd_.clearTargetSurface();
    GrafState saved = qd_.state();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    qd_.setForeColor({0, 0, 0});
    qd_.setBackColor({255, 255, 255});

    // Drop shadow + classic modal double-bordered alert frame
    qd_.fillRect({static_cast<int16_t>(bounds.top + 3), bounds.right,
                  static_cast<int16_t>(bounds.bottom + 3), static_cast<int16_t>(bounds.right + 3)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({bounds.bottom, static_cast<int16_t>(bounds.left + 3),
                  static_cast<int16_t>(bounds.bottom + 3), static_cast<int16_t>(bounds.right + 3)}, QuickDraw::PAT_BLACK);
    qd_.fillRect(bounds, QuickDraw::PAT_WHITE);
    qd_.frameRect(bounds);
    qd_.frameRect({static_cast<int16_t>(bounds.top + 3), static_cast<int16_t>(bounds.left + 3),
                   static_cast<int16_t>(bounds.bottom - 3), static_cast<int16_t>(bounds.right - 3)});

    qd_.setClipRect(bounds);

    // Draw authentic System Resource File (refNum=1) Stop/Note/Caution 32x32 ICON!
    int16_t iconId = -1;
    if (trapOp == 0xA986) iconId = 0;      // _StopAlert -> ICON 0
    else if (trapOp == 0xA987) iconId = 1; // _NoteAlert -> ICON 1
    else if (trapOp == 0xA988) iconId = 2; // _CautionAlert -> ICON 2
    if (iconId >= 0) {
        uint32_t iconH = loadResourceHandle(fourCC("ICON"), iconId);
        if (iconH) {
            uint32_t ip = mem_.derefHandle(iconH);
            if (ip && mem_.getHandleSize(iconH) >= 128) {
                uint8_t iconBits[128];
                mem_.readBytes(ip, iconBits, 128);
                qd_.drawIcon32(iconBits, nullptr, bounds.left + 16, bounds.top + 16, false);
            }
        }
    }

    auto substParams = [&](std::string s) {
        for (int p = 0; p < 4; ++p) {
            std::string tok = "^" + std::to_string(p);
            size_t pos = 0;
            while ((pos = s.find(tok, pos)) != std::string::npos) {
                s.replace(pos, 2, paramText_[p]);
                pos += paramText_[p].size();
            }
        }
        return s;
    };

    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    for (size_t i = 0; i < items.size(); ++i) {
        const auto& it = items[i];
        if (it.hidden) continue;
        MacRect gr = {
            static_cast<int16_t>(bounds.top + it.box.top),
            static_cast<int16_t>(bounds.left + it.box.left),
            static_cast<int16_t>(bounds.top + it.box.bottom),
            static_cast<int16_t>(bounds.left + it.box.right)
        };
        int bt = it.itemType & 0x7F;
        if (bt == 4 || bt == 7) {
            qd_.drawButton(gr, it.text.empty() ? "OK" : it.text, i == 0);
        } else if (bt == 32 && it.handle) {
            uint32_t ip = mem_.derefHandle(it.handle);
            if (ip && mem_.getHandleSize(it.handle) >= 128) {
                uint8_t iconBits[128];
                mem_.readBytes(ip, iconBits, 128);
                qd_.drawIcon32(iconBits, nullptr, gr.left, gr.top, false);
            }
        } else if (bt == 8 || bt == 16) {
            std::string txt = substParams(it.text);
            int maxW = std::max(24, gr.width() - 4);
            int curY = gr.top + 12;
            size_t p = 0;
            while (p < txt.size() && curY <= gr.bottom + 4) {
                size_t lineEnd = p;
                size_t lastSpace = std::string::npos;
                while (lineEnd < txt.size() && txt[lineEnd] != '\r' && txt[lineEnd] != '\n') {
                    if (txt[lineEnd] == ' ') lastSpace = lineEnd;
                    std::string cand = txt.substr(p, lineEnd - p + 1);
                    if (BitmapFonts::stringWidth(FONT_CHICAGO, cand) > maxW && lineEnd > p) {
                        if (lastSpace != std::string::npos && lastSpace > p) lineEnd = lastSpace;
                        break;
                    }
                    ++lineEnd;
                }
                qd_.drawStringAt(static_cast<int16_t>(gr.left + 2), static_cast<int16_t>(curY),
                                 txt.substr(p, lineEnd - p));
                p = lineEnd;
                while (p < txt.size() && (txt[p] == ' ' || txt[p] == '\r' || txt[p] == '\n')) ++p;
                curY += 14;
            }
        }
    }

    qd_.state() = saved;
    qd_.setTargetSurface(savedSurf);
    mem_.markDisplayDirty();
}

void Toolbox::prepareForMixedModeBridge(const ResourceFork& rsrc, const MountedVolume* volume) {
    // Initialize lightweight 68k execution environment inside the active PPC app's shared RAM
    // without touching PPC display/heap state, so CallUniversalProc -> 68k MDRV #11 works natively!
    appRunning_ = false;
    appCrashed_ = false;
    mixedModeActive_ = true;
    dbStream_ = {};
    soundDriverAsyncPB_ = 0;
    dbBackDepth_ = 0;
    dbBackReturned_ = false;
    mixedModeDepth_ = 0;
    mixedModeReturned_ = false;
    vfs_.reset();
    vfs_.initApplication("", rsrc, {}, 0);
    if (volume) {
        vfs_.mountVolume(*volume, MacVFS::APP_DIR_ID);
    }

    // Ensure 68k stack, SdVolume (unmuted!), and finish trampolines are allocated in shared heap
    uint32_t stackBuf = mem_.newPtr(65536u, true);
    cpu_.reset();
    cpu_.halted = false;
    cpu_.a[7] = stackBuf ? ((stackBuf + 65024u) & 0x00FFFFFCu) : (HEAP_END - 4096u);
    cpu_.a[5] = mem_.read32(lm::CurrentA5);
    mem_.write8(0x0260, 7); // SdVolume = max (required by MDRV #11 synth!)
    dbBackFinishTramp_ = mem_.newPtr(4, true);
    if (dbBackFinishTramp_) mem_.write16(dbBackFinishTramp_, 0xAE7D);
    mixedModeFinishTramp_ = mem_.newPtr(4, true);
    if (mixedModeFinishTramp_) mem_.write16(mixedModeFinishTramp_, 0xAE7B);
    cpu_.setTrapHandler([this](uint16_t op, M68kCPU&) { handleTrap(op); });
}

uint32_t Toolbox::call68kMixedMode(uint32_t proc68k, uint32_t procInfo, const uint32_t* args, int nargs) {
    proc68k &= 0x00FFFFFFu;
    if (!proc68k || proc68k >= RAM_SIZE || !mixedModeFinishTramp_ || mixedModeDepth_ >= 4 || cpu_.halted) {
        return 0;
    }

    uint32_t savedD[8], savedA[8];
    for (int i = 0; i < 8; ++i) { savedD[i] = cpu_.d[i]; savedA[i] = cpu_.a[i]; }
    uint32_t savedPC = cpu_.pc;
    uint16_t savedSR = cpu_.sr;
    bool savedYield = cpu_.yieldRequested;
    bool savedIdle = idleYieldFrame_;
    uint32_t savedTrampRet = trampolineReturnPC_;

    uint32_t conv = procInfo & 0x0Fu;
    uint32_t resSize = (procInfo >> 4) & 0x03u;
    uint32_t cStackCleanBytes = 0;

    auto setRegByMixedModeCode = [&](uint32_t code, uint32_t val) {
        switch (code & 0x0Fu) {
            case 0: cpu_.d[0] = val; break;
            case 1: cpu_.d[1] = val; break;
            case 2: cpu_.d[2] = val; break;
            case 3: cpu_.d[3] = val; break;
            case 4: cpu_.a[0] = val; break;
            case 5: cpu_.a[1] = val; break;
            case 6: cpu_.a[2] = val; break;
            case 7: cpu_.a[3] = val; break;
            case 8: cpu_.d[4] = val; break;
            case 9: cpu_.d[5] = val; break;
            case 10: cpu_.d[6] = val; break;
            case 11: cpu_.d[7] = val; break;
            case 12: cpu_.a[4] = val; break;
            case 13: cpu_.a[5] = val; break;
            case 14: cpu_.a[6] = val; break;
            default: break;
        }
    };
    auto getRegByMixedModeCode = [&](uint32_t code) -> uint32_t {
        switch (code & 0x0Fu) {
            case 0: return cpu_.d[0];
            case 1: return cpu_.d[1];
            case 2: return cpu_.d[2];
            case 3: return cpu_.d[3];
            case 4: return cpu_.a[0];
            case 5: return cpu_.a[1];
            case 6: return cpu_.a[2];
            case 7: return cpu_.a[3];
            case 8: return cpu_.d[4];
            case 9: return cpu_.d[5];
            case 10: return cpu_.d[6];
            case 11: return cpu_.d[7];
            case 12: return cpu_.a[4];
            case 13: return cpu_.a[5];
            case 14: return cpu_.a[6];
            default: return cpu_.d[0];
        }
    };

    if (procInfo == 0u) {
        // Legacy VBL / raw ProcPtr call without ProcInfo: pass arg[0] in A0 and push on stack
        if (nargs > 0 && args) {
            cpu_.a[0] = args[0];
            cpu_.d[0] = args[0];
        }
    } else if (conv == 2u) { // kRegisterBased
        for (int i = 0; i < 4 && i < nargs && args; ++i) {
            uint32_t field = (procInfo >> (11 + i * 5)) & 0x1Fu;
            uint32_t sz = field & 0x03u;
            if (sz == 0) break;
            uint32_t regCode = (field >> 2) & 0x07u;
            uint32_t v = args[i];
            if (sz == 1) v &= 0xFFu;
            else if (sz == 2) v &= 0xFFFFu;
            setRegByMixedModeCode(regCode, v);
        }
    } else if (conv == 1u || conv == 8u) { // kCStackBased / kThinkCStackBased
        uint32_t pSizes[13];
        int pCount = 0;
        for (int i = 0; i < 13 && i < nargs; ++i) {
            uint32_t sz = (procInfo >> (6 + i * 2)) & 0x03u;
            if (sz == 0) break;
            pSizes[pCount++] = sz;
        }
        for (int i = pCount - 1; i >= 0; --i) {
            uint32_t v = args ? args[i] : 0;
            if (pSizes[i] == 3) { cpu_.push32(v); cStackCleanBytes += 4; }
            else { cpu_.push16(static_cast<uint16_t>(v & 0xFFFFu)); cStackCleanBytes += 2; }
        }
    } else { // kPascalStackBased (0) or dispatched Pascal (4, 5, 7)
        if (resSize == 3) cpu_.push32(0);
        else if (resSize == 1 || resSize == 2) cpu_.push16(0);

        int shift = (conv == 4u || conv == 5u || conv == 7u) ? 10 : 6;
        if ((conv == 4u || conv == 5u) && nargs > 0 && args) {
            if (conv == 4u) cpu_.d[0] = args[0];
            else cpu_.d[1] = args[0];
        }
        int startIdx = (conv == 4u || conv == 5u) ? 1 : 0;
        for (int i = startIdx; i < nargs && shift <= 30; ++i, shift += 2) {
            uint32_t sz = (procInfo >> shift) & 0x03u;
            if (sz == 0) break;
            uint32_t v = args ? args[i] : 0;
            if (sz == 1) cpu_.push16(static_cast<uint16_t>((v & 0xFFu) << 8));
            else if (sz == 2) cpu_.push16(static_cast<uint16_t>(v & 0xFFFFu));
            else cpu_.push32(v);
        }
    }

    cpu_.push32(mixedModeFinishTramp_);
    cpu_.pc = proc68k;
    cpu_.yieldRequested = false;
    mixedModeDepth_++;
    mixedModeReturned_ = false;

    int budget = 1000000;
    while (!mixedModeReturned_ && !cpu_.halted && budget > 0) {
        int ran = cpu_.run(std::min(budget, 8192));
        budget -= ran;
        if (ran == 0) break;
    }

    uint32_t result = 0;
    if (procInfo == 0u) {
        result = cpu_.d[0];
    } else if (conv == 2u) {
        if (resSize != 0) {
            uint32_t rReg = (procInfo >> 6) & 0x1Fu;
            result = getRegByMixedModeCode(rReg);
            if (resSize == 1) result &= 0xFFu;
            else if (resSize == 2) result &= 0xFFFFu;
        }
    } else if (conv == 1u || conv == 8u) {
        cpu_.a[7] += cStackCleanBytes;
        result = cpu_.d[0];
        if (resSize == 1) result &= 0xFFu;
        else if (resSize == 2) result &= 0xFFFFu;
    } else {
        if (resSize == 1) result = (cpu_.pop16() >> 8) & 0xFFu;
        else if (resSize == 2) result = cpu_.pop16();
        else if (resSize == 3) result = cpu_.pop32();
    }

    mixedModeDepth_--;
    for (int i = 0; i < 8; ++i) { cpu_.d[i] = savedD[i]; cpu_.a[i] = savedA[i]; }
    cpu_.pc = savedPC;
    cpu_.sr = savedSR;
    cpu_.yieldRequested = savedYield;
    idleYieldFrame_ = savedIdle;
    trampolineReturnPC_ = savedTrampRet;
    return result;
}

void Toolbox::pumpMixedModeFrame() {
    if (!mixedModeActive_ || cpu_.halted) return;
    ticks_ = mem_.read32(lm::Ticks);
    if (dbStream_.active) {
        pumpDoubleBufferAudio();
    }
}

void Toolbox::pumpDoubleBufferAudio() {
    if (!dbStream_.active || !audio_ || (!appRunning_ && !mixedModeActive_) || cpu_.halted || dbBackDepth_ > 0) return;
    int chId = static_cast<int>(dbStream_.chan & 0x00FFFFFFu);
    int safety = 0;
    while (dbStream_.active && !cpu_.halted && audio_->queuedStreamFrames(chId) < 4096u && safety++ < 8) {
        uint32_t dbPtr = dbStream_.bufPtr[dbStream_.nextBuf] & 0x00FFFFFFu;
        if (!dbPtr || dbPtr + 16u > RAM_SIZE) {
            dbStream_.active = false;
            break;
        }
        uint32_t numFrames = mem_.read32(dbPtr + 0);
        uint32_t flags     = mem_.read32(dbPtr + 4);
        if ((flags & 1u) == 0u) {
            if (dbStream_.doubleBackProc) {
                invokeDoubleBackProc(dbStream_.doubleBackProc, dbStream_.chan, dbPtr);
                numFrames = mem_.read32(dbPtr + 0);
                flags     = mem_.read32(dbPtr + 4);
            }
            if ((flags & 1u) == 0u) break;
        }

        uint32_t dataAddr = (dbPtr + 16u) & 0x00FFFFFFu;
        size_t bpf = static_cast<size_t>(std::max(1, dbStream_.numChannels) * std::max(1, dbStream_.sampleSize / 8));
        size_t maxFrames = (dataAddr < RAM_SIZE) ? ((RAM_SIZE - dataAddr) / bpf) : 0;
        size_t framesToPush = std::min<size_t>(numFrames, maxFrames);
        if (framesToPush > 0) {
            audio_->enqueueStreamPcm(chId, mem_.rawRam() + dataAddr, framesToPush,
                                     dbStream_.numChannels, dbStream_.sampleSize, dbStream_.sampleRate);
        }

        // Clear dbBufferReady (bit 0) and alternate buffer
        mem_.write32(dbPtr + 4, flags & ~1u);
        dbStream_.nextBuf ^= 1;

        if ((flags & 4u) != 0u) { // dbLastBuffer
            dbStream_.active = false;
            break;
        }
        if (dbStream_.doubleBackProc) {
            invokeDoubleBackProc(dbStream_.doubleBackProc, dbStream_.chan, dbPtr);
        }
    }
}

bool Toolbox::handleSoundDispatch() {
    uint32_t d0 = cpu_.d[0];
    if ((d0 & 0xFFFFu) == 0x000Cu) {
        return handleSpeechManager(); // Speech Synthesis Manager (MacinTalk)
    }
    switch (d0) {
        case 0x00040004u: { // MIDISignIn(clientID:4, refCon:4, icon:4, name:4) -> OSErr(2)
            cpu_.a[7] += 16;
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(-250)); // midiNoClientErr -> cleanly disables MIDI
            return true;
        }
        case 0x001C0004u: { // MIDIAddPort(clientID:4, bufSize:2, VAR refnum:4, init:4) -> OSErr(2)
            cpu_.a[7] += 14;
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(-250));
            return true;
        }
        case 0x004C0004u: { // MIDIRemovePort(refnum:2) -> void
            cpu_.pop16();
            return true;
        }
        case 0x00080004u: { // MIDISignOut(clientID:4) -> void
            cpu_.pop32();
            return true;
        }
        case 0x00000010u: { // MACEVersion() -> NumVersion(4)
            mem_.write32(cpu_.a[7], 0x01008000u); // MACE 1.0
            return true;
        }
        case 0x00080010u: // Exp1to3(inBuf, outBuf, cnt, inState, outState, numCh, whichCh)
        case 0x0E080010u:
        case 0x000C0010u: // Exp1to6(inBuf, outBuf, cnt, inState, outState, numCh, whichCh)
        case 0x0E0C0010u: {
            uint32_t whichCh = cpu_.pop32();
            uint32_t numCh   = std::max<uint32_t>(1u, cpu_.pop32());
            uint32_t outStP  = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t inStP   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t cnt     = cpu_.pop32();
            uint32_t outBufP = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t inBufP  = cpu_.pop32() & 0x00FFFFFFu;
            bool is1to6 = ((d0 & 0x00FF0000u) == 0x000C0000u);
            if (inBufP && outBufP && cnt > 0 && inBufP < RAM_SIZE && outBufP < RAM_SIZE) {
                uint32_t inStride = (is1to6 ? 1u : 2u) * numCh;
                uint32_t maxPkts = std::min<uint32_t>(cnt, std::min<uint32_t>((RAM_SIZE - inBufP) / inStride,
                                                                              (RAM_SIZE - outBufP) / 6u));
                if (maxPkts > 0) {
                    std::vector<uint8_t> inBuf(static_cast<size_t>(maxPkts) * inStride);
                    std::vector<uint8_t> outBuf(static_cast<size_t>(maxPkts) * 6u);
                    mem_.readBytes(inBufP, inBuf.data(), static_cast<uint32_t>(inBuf.size()));
                    uint8_t stIn[MacAudio::MACE_STATE_BLOCK_SIZE]{};
                    uint8_t stOut[MacAudio::MACE_STATE_BLOCK_SIZE]{};
                    const uint8_t* pInSt = nullptr;
                    if (inStP && inStP + MacAudio::MACE_STATE_BLOCK_SIZE <= RAM_SIZE) {
                        mem_.readBytes(inStP, stIn, MacAudio::MACE_STATE_BLOCK_SIZE);
                        pInSt = stIn;
                    }
                    uint8_t* pOutSt = (outStP && outStP + MacAudio::MACE_STATE_BLOCK_SIZE <= RAM_SIZE) ? stOut : nullptr;
                    if (is1to6) MacAudio::exp1to6(inBuf.data(), outBuf.data(), maxPkts, pInSt, pOutSt, numCh, whichCh);
                    else        MacAudio::exp1to3(inBuf.data(), outBuf.data(), maxPkts, pInSt, pOutSt, numCh, whichCh);
                    mem_.writeBytes(outBufP, outBuf.data(), static_cast<uint32_t>(outBuf.size()));
                    if (pOutSt) mem_.writeBytes(outStP, stOut, MacAudio::MACE_STATE_BLOCK_SIZE);
                }
            }
            return true;
        }
        case 0x000C0008u: { // SndSoundManagerVersion() -> NumVersion(4)
            mem_.write32(cpu_.a[7], 0x03008000u); // Sound Manager 3.0.0
            return true;
        }
        case 0x00180008u: // SndGetSysBeepState(VAR state:4) -> void
        case 0x02180008u: {
            uint32_t ptr = cpu_.pop32() & 0x00FFFFFFu;
            if (ptr) mem_.write16(ptr, sysBeepEnabled_ ? 1u : 0u); // sysBeepEnable(1) / sysBeepDisable(0)
            return true;
        }
        case 0x001C0008u: // SndSetSysBeepState(state:2) -> OSErr(2)
        case 0x011C0008u: {
            int16_t state = static_cast<int16_t>(cpu_.pop16());
            sysBeepEnabled_ = (state != 0);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x00200008u: { // SndPlayDoubleBuffer(chan:4, theParams:4) -> OSErr(2)
            uint32_t params = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t chan   = cpu_.pop32() & 0x00FFFFFFu;
            if (params && params + 24u <= RAM_SIZE) {
                dbStream_ = {};
    soundDriverAsyncPB_ = 0;
                dbStream_.active = true;
                dbStream_.chan = chan;
                dbStream_.headerPtr = params;
                dbStream_.numChannels = std::clamp<int>(static_cast<int16_t>(mem_.read16(params + 0)), 1, 2);
                int bits = static_cast<int16_t>(mem_.read16(params + 2));
                dbStream_.sampleSize = (bits == 16) ? 16 : 8;
                uint32_t fixedRate = mem_.read32(params + 8);
                dbStream_.sampleRate = (fixedRate > 0) ? (static_cast<double>(fixedRate) / 65536.0) : 22254.54545;
                dbStream_.bufPtr[0] = mem_.read32(params + 12) & 0x00FFFFFFu;
                dbStream_.bufPtr[1] = mem_.read32(params + 16) & 0x00FFFFFFu;
                dbStream_.doubleBackProc = mem_.read32(params + 20) & 0x00FFFFFFu;
                dbStream_.nextBuf = 0;
                if (audio_) audio_->stopStream(static_cast<int>(chan));
                pumpDoubleBufferAudio();
            }
            mem_.write16(cpu_.a[7], 0); // noErr (MDRV #11 requires success!)
            return true;
        }
        case 0x00240008u: { // SndStartFilePlay(...) -> OSErr(2) (28 param bytes)
            cpu_.a[7] += 28;
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(-200));
            return true;
        }
        case 0x00280008u: { // SndPauseFilePlay(chan:4) -> OSErr(2)
            cpu_.pop32();
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x002C0008u: { // SndStopFilePlay(chan:4, quietNow:2) -> OSErr(2)
            cpu_.pop16();
            cpu_.pop32();
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x05100008u: // SndChannelStatus(chan:4, theLength:2, theStatus:4) -> OSErr(2)
        case 0x00100008u: {
            uint32_t statusPtr = cpu_.pop32();
            uint16_t len       = cpu_.pop16();
            uint32_t chan      = cpu_.pop32();
            if (statusPtr && len > 0) {
                mem_.zeroBytes(statusPtr, std::min<uint32_t>(len, 64u));
                if (len >= 18) {
                    bool busy = audio_ ? audio_->isChannelBusy(static_cast<int>(chan & 0x00FFFFFFu)) : false;
                    mem_.write8(statusPtr + 16, busy ? 1 : 0); // scChannelBusy
                    mem_.write8(statusPtr + 17, 0);            // scChannelPaused
                }
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x03140008u: // SndManagerStatus(theLength:2, theStatus:4) -> OSErr(2)
        case 0x00140008u: {
            uint32_t statusPtr = cpu_.pop32();
            uint16_t len       = cpu_.pop16();
            if (statusPtr && len > 0) mem_.zeroBytes(statusPtr, std::min<uint32_t>(len, 64u));
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x02240018u: // GetSysBeepVolume(VAR level:4) -> OSErr(2)
        case 0x00240018u: {
            uint32_t ptr = cpu_.pop32() & 0x00FFFFFFu;
            if (ptr) mem_.write32(ptr, sysBeepVolume_);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x02280018u: // SetSysBeepVolume(level:4) -> OSErr(2)
        case 0x00280018u: {
            sysBeepVolume_ = cpu_.pop32();
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x02300018u: // SetDefaultOutputVolume(level:4) -> OSErr(2)
        case 0x00300018u: {
            outputVolume_ = cpu_.pop32();
            if (audio_) {
                uint16_t left  = static_cast<uint16_t>(outputVolume_ & 0xFFFFu);
                uint16_t right = static_cast<uint16_t>((outputVolume_ >> 16) & 0xFFFFu);
                float v = std::min(1.0f, static_cast<float>(std::max(left, right)) / 256.0f);
                audio_->setVolume(v);
            }
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0x022C0018u: // GetDefaultOutputVolume(VAR level:4) -> OSErr(2)
        case 0x002C0018u: {
            uint32_t ptr = cpu_.pop32() & 0x00FFFFFFu;
            if (ptr) mem_.write32(ptr, outputVolume_);
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        default: {
            // General Sound Manager 3.0 SoundDispatch: bits 24..31 = word count of params
            uint32_t words = (d0 >> 24) & 0xFFu;
            if (words > 0) cpu_.a[7] += words * 2u;
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
    }
}

bool Toolbox::handlePaletteDispatch() {
    // _PaletteDispatch (0xAAA2): D0.W high byte = param byte count, low byte = selector
    uint16_t d0 = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
    uint8_t sel = static_cast<uint8_t>(d0 & 0xFFu);
    uint32_t paramBytes = (d0 >> 8) & 0xFFu;
    switch (sel) {
        case 0x14: { // HasDepth(gd:4, depth:2, whichFlags:2, flags:2) -> int16 mode (nonzero = supported!)
            int16_t flags      = static_cast<int16_t>(cpu_.pop16());
            int16_t whichFlags = static_cast<int16_t>(cpu_.pop16());
            int16_t depth      = static_cast<int16_t>(cpu_.pop16());
            uint32_t gd        = cpu_.pop32();
            int16_t mode = colorQD_.hasDepth(gd, depth, whichFlags, flags);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(mode));
            return true;
        }
        case 0x13: { // SetDepth(gd:4, newDepth:2, whichFlags:2, flags:2) -> OSErr(2)
            int16_t flags      = static_cast<int16_t>(cpu_.pop16());
            int16_t whichFlags = static_cast<int16_t>(cpu_.pop16());
            int16_t newDepth   = static_cast<int16_t>(cpu_.pop16());
            uint32_t gd        = cpu_.pop32();
            int16_t err = colorQD_.setDepth(gd, newDepth, whichFlags, flags);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(err));
            return true;
        }
        case 0x0D: { colorQD_.saveFore(currentPort_, cpu_.pop32()); return true; }    // SaveFore
        case 0x0F: { colorQD_.restoreFore(currentPort_, cpu_.pop32()); return true; } // RestoreFore
        case 0x0E: { colorQD_.saveBack(currentPort_, cpu_.pop32()); return true; }    // SaveBack
        case 0x10: { colorQD_.restoreBack(currentPort_, cpu_.pop32()); return true; } // RestoreBack
        case 0x15: { mem_.write16(cpu_.a[7], 0x0202u); return true; }                 // PMgrVersion
        case 0x16: { // NSetPalette(dstWindow:4, srcPalette:4, nCUpdates:2)
            int16_t upd  = static_cast<int16_t>(cpu_.pop16());
            uint32_t pal = cpu_.pop32();
            uint32_t win = cpu_.pop32();
            colorQD_.nSetPalette(win, pal, upd);
            return true;
        }
        case 0x02: { colorQD_.restoreDeviceClut(cpu_.pop32()); return true; } // RestoreDeviceClut
        default: {
            if (paramBytes > 0) cpu_.a[7] += paramBytes;
            return true;
        }
    }
}

void Toolbox::refreshStdFileEntries() {
    stdFile_.entries.clear();
    auto children = vfs_.listChildren(stdFile_.curDirId);
    auto typeMatches = [&](const MacVFS::VfsNode& n) -> bool {
        if (stdFile_.isPut || stdFile_.wantedTypes.empty()) return true;
        for (uint32_t t : stdFile_.wantedTypes) {
            if (n.fileType == t) return true;
        }
        return false;
    };
    std::vector<StdFileEntry> dirs;
    std::vector<StdFileEntry> files;
    for (const auto* n : children) {
        if (!n) continue;
        if (n->isDir) {
            dirs.push_back({n->id, n->name, true, 0});
        } else if (n->id != vfs_.appNodeID() && n->id != MacVFS::SYS_FILE_NODE_ID && typeMatches(*n)) {
            files.push_back({n->id, n->name, false, n->fileType});
        }
    }
    auto byName = [](const StdFileEntry& a, const StdFileEntry& b) {
        return a.name < b.name;
    };
    std::sort(dirs.begin(), dirs.end(), byName);
    std::sort(files.begin(), files.end(), byName);
    stdFile_.entries.insert(stdFile_.entries.end(), dirs.begin(), dirs.end());
    stdFile_.entries.insert(stdFile_.entries.end(), files.begin(), files.end());
    if (stdFile_.entries.empty()) {
        stdFile_.selectedIdx = -1;
        stdFile_.scrollTop = 0;
    } else {
        stdFile_.selectedIdx = std::clamp(stdFile_.selectedIdx, 0, static_cast<int>(stdFile_.entries.size()) - 1);
        stdFile_.scrollTop = std::clamp(stdFile_.scrollTop, 0, std::max(0, static_cast<int>(stdFile_.entries.size()) - 7));
    }
    stdFile_.needsRedraw = true;
}

void Toolbox::drawStdFileDialog() {
    PortSurface savedSurf = qd_.targetSurface();
    qd_.clearTargetSurface();
    GrafState saved = qd_.state();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    qd_.setForeColor({0, 0, 0});
    qd_.setBackColor({255, 255, 255});

    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    int dw = 344, dh = stdFile_.isPut ? 224 : 186;
    int dl = std::max(8, (sw - dw) / 2);
    int dt = std::max(28, (sh - dh) / 2);
    MacRect dlg = {static_cast<int16_t>(dt), static_cast<int16_t>(dl),
                   static_cast<int16_t>(dt + dh), static_cast<int16_t>(dl + dw)};

    // Classic Mac OS 7.5.5 double-bordered modal dialog with drop shadow
    qd_.fillRect({static_cast<int16_t>(dlg.top + 3), dlg.right,
                  static_cast<int16_t>(dlg.bottom + 3), static_cast<int16_t>(dlg.right + 3)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({dlg.bottom, static_cast<int16_t>(dlg.left + 3),
                  static_cast<int16_t>(dlg.bottom + 3), static_cast<int16_t>(dlg.right + 3)}, QuickDraw::PAT_BLACK);
    qd_.fillRect(dlg, QuickDraw::PAT_WHITE);
    qd_.frameRect(dlg);
    qd_.frameRect({static_cast<int16_t>(dlg.top + 3), static_cast<int16_t>(dlg.left + 3),
                   static_cast<int16_t>(dlg.bottom - 3), static_cast<int16_t>(dlg.right - 3)});

    // Folder popup header (clicking navigates up to parent folder!)
    MacRect hdr = {static_cast<int16_t>(dt + 12), static_cast<int16_t>(dl + 14),
                   static_cast<int16_t>(dt + 30), static_cast<int16_t>(dl + 230)};
    qd_.fillRect(hdr, QuickDraw::PAT_WHITE);
    qd_.frameRect(hdr);
    const MacVFS::VfsNode* curDir = vfs_.findNodeById(stdFile_.curDirId);
    std::string dirName = curDir ? curDir->name : vfs_.volumeName();
    qd_.state().txFont = FONT_CHICAGO;
    qd_.state().txMode = srcOr;
    qd_.drawStringAt(static_cast<int16_t>(hdr.left + 6), static_cast<int16_t>(hdr.top + 13), dirName);
    if (stdFile_.curDirId != MacVFS::ROOT_DIR_ID) {
        qd_.drawStringAt(static_cast<int16_t>(hdr.right - 22), static_cast<int16_t>(hdr.top + 13), "..");
    }

    // Volume label on top-right
    qd_.drawStringAt(static_cast<int16_t>(dl + 242), static_cast<int16_t>(dt + 25), vfs_.volumeName());

    // File list box (7 visible rows x 16px = 112px tall)
    MacRect listR = {static_cast<int16_t>(dt + 36), static_cast<int16_t>(dl + 14),
                     static_cast<int16_t>(dt + 150), static_cast<int16_t>(dl + 230)};
    qd_.fillRect(listR, QuickDraw::PAT_WHITE);
    qd_.frameRect(listR);

    constexpr int kVisRows = 7;
    for (int row = 0; row < kVisRows; ++row) {
        int idx = stdFile_.scrollTop + row;
        if (idx >= static_cast<int>(stdFile_.entries.size())) break;
        const auto& e = stdFile_.entries[static_cast<size_t>(idx)];
        MacRect rowR = {static_cast<int16_t>(listR.top + 1 + row * 16), static_cast<int16_t>(listR.left + 1),
                        static_cast<int16_t>(listR.top + 1 + (row + 1) * 16), static_cast<int16_t>(listR.right - 1)};
        bool sel = (idx == stdFile_.selectedIdx);
        if (sel) {
            qd_.fillRect(rowR, QuickDraw::PAT_BLACK);
            qd_.state().txMode = srcBic;
        } else {
            qd_.state().txMode = srcOr;
        }
        std::string label = e.isDir ? ("[" + e.name + "]") : e.name;
        if (label.size() > 26) label = label.substr(0, 25) + ".";
        qd_.drawStringAt(static_cast<int16_t>(rowR.left + 6), static_cast<int16_t>(rowR.top + 12), label);
        qd_.state().txMode = srcOr;
    }

    // Right-hand buttons: Up, Cancel, Primary (Save or Open)
    MacRect upBtn = {static_cast<int16_t>(dt + 40), static_cast<int16_t>(dl + 244),
                     static_cast<int16_t>(dt + 60), static_cast<int16_t>(dl + 330)};
    MacRect cancelBtn = {static_cast<int16_t>(dt + 96), static_cast<int16_t>(dl + 244),
                         static_cast<int16_t>(dt + 116), static_cast<int16_t>(dl + 330)};
    MacRect okBtn = {static_cast<int16_t>(dt + 126), static_cast<int16_t>(dl + 244),
                     static_cast<int16_t>(dt + 146), static_cast<int16_t>(dl + 330)};

    qd_.drawButton(upBtn, "Up", false, false);
    qd_.drawButton(cancelBtn, "Cancel", false, false);
    bool selIsDir = (stdFile_.selectedIdx >= 0 &&
                     stdFile_.selectedIdx < static_cast<int>(stdFile_.entries.size()) &&
                     stdFile_.entries[static_cast<size_t>(stdFile_.selectedIdx)].isDir);
    std::string okLabel = stdFile_.isPut ? (selIsDir && stdFile_.filename.empty() ? "Open" : "Save") : "Open";
    qd_.drawButton(okBtn, okLabel, true, false);

    // PutFile filename prompt + edit box
    if (stdFile_.isPut) {
        std::string pr = stdFile_.prompt.empty() ? "Save document as:" : stdFile_.prompt;
        if (pr.size() > 38) pr.resize(38);
        qd_.drawStringAt(static_cast<int16_t>(dl + 14), static_cast<int16_t>(dt + 172), pr);
        MacRect editR = {static_cast<int16_t>(dt + 180), static_cast<int16_t>(dl + 14),
                         static_cast<int16_t>(dt + 202), static_cast<int16_t>(dl + 330)};
        qd_.fillRect(editR, QuickDraw::PAT_WHITE);
        qd_.frameRect(editR);
        std::string shown = stdFile_.filename + "|";
        qd_.drawStringAt(static_cast<int16_t>(editR.left + 6), static_cast<int16_t>(editR.top + 15), shown);
    }

    qd_.state() = saved;
    qd_.setTargetSurface(savedSurf);
    mem_.markDisplayDirty();
    stdFile_.needsRedraw = false;
}

void Toolbox::writeStdFileReply(uint32_t replyPtr, bool isPut, bool isStd7, bool good,
                                int32_t dirId, const std::string& name, uint32_t fileType) {
    if (!replyPtr) return;
    mem_.zeroBytes(replyPtr, isStd7 ? 88u : 74u);
    if (!good) return;

    if (isStd7) {
        bool replacing = isPut && (vfs_.resolveNode(MacVFS::DEFAULT_VREFNUM, dirId, name) != nullptr);
        mem_.write8(replyPtr + 0, 1);                      // sfGood = true
        mem_.write8(replyPtr + 1, replacing ? 1 : 0);      // sfReplacing
        mem_.write32(replyPtr + 2, fileType);              // sfType
        mem_.write16(replyPtr + 6, static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM));
        mem_.write32(replyPtr + 8, static_cast<uint32_t>(dirId));
        mem_.writePString(replyPtr + 12, name, 63);
    } else {
        int16_t wd = MacVFS::PREFS_WD_REFNUM;
        if (dirId == MacVFS::PREFS_DIR_ID) wd = MacVFS::PREFS_WD_REFNUM;
        else if (dirId == vfs_.appDirID()) wd = MacVFS::APP_WD_REFNUM;
        else if (dirId == MacVFS::SYS_DIR_ID) wd = MacVFS::SYS_WD_REFNUM;
        else vfs_.openWD(MacVFS::DEFAULT_VREFNUM, dirId, fourCC("STDF"), wd);
        mem_.write8(replyPtr + 0, 1);                      // good = true
        mem_.write8(replyPtr + 1, 0);                      // copy = false
        mem_.write32(replyPtr + 2, fileType);              // fType
        mem_.write16(replyPtr + 6, static_cast<uint16_t>(wd));
        mem_.write16(replyPtr + 8, 0);                     // version
        mem_.writePString(replyPtr + 10, name, 63);        // fName
    }
}

bool Toolbox::handlePack3StdFile() {
    auto peekArgs = [&](int16_t& sel, uint32_t& replyPtr, uint32_t& origNamePtr, uint32_t& promptPtr,
                        int16_t& numTypes, uint32_t& typeListPtr, bool& isPut, bool& isStd7, uint32_t& totalPopBytes) -> bool {
        uint32_t sp = cpu_.a[7];
        sel = static_cast<int16_t>(mem_.read16(sp));
        replyPtr = 0; origNamePtr = 0; promptPtr = 0; numTypes = 0; typeListPtr = 0;
        isPut = false; isStd7 = false; totalPopBytes = 0;
        switch (sel) {
            case 1: // SFPutFile(where:4, prompt:4, origName:4, dlgHook:4, reply:4) = 20B
                replyPtr = mem_.read32(sp + 2); origNamePtr = mem_.read32(sp + 10); promptPtr = mem_.read32(sp + 14);
                isPut = true; totalPopBytes = 22; return true;
            case 2: // SFGetFile(where:4, prompt:4, fileFilter:4, numTypes:2, typeList:4, dlgHook:4, reply:4) = 26B
                replyPtr = mem_.read32(sp + 2); typeListPtr = mem_.read32(sp + 10);
                numTypes = static_cast<int16_t>(mem_.read16(sp + 14)); promptPtr = mem_.read32(sp + 20);
                totalPopBytes = 28; return true;
            case 3: // SFPPutFile(where:4, prompt:4, origName:4, dlgHook:4, reply:4, dlgID:2, filterProc:4) = 26B
                replyPtr = mem_.read32(sp + 8); origNamePtr = mem_.read32(sp + 16); promptPtr = mem_.read32(sp + 20);
                isPut = true; totalPopBytes = 28; return true;
            case 4: // SFPGetFile(where:4, prompt:4, fileFilter:4, numTypes:2, typeList:4, dlgHook:4, reply:4, dlgID:2, filterProc:4) = 32B
                replyPtr = mem_.read32(sp + 8); typeListPtr = mem_.read32(sp + 16);
                numTypes = static_cast<int16_t>(mem_.read16(sp + 20)); promptPtr = mem_.read32(sp + 26);
                totalPopBytes = 34; return true;
            case 5: // StandardPutFile(prompt:4, defaultName:4, reply:4) = 12B
                replyPtr = mem_.read32(sp + 2); origNamePtr = mem_.read32(sp + 6); promptPtr = mem_.read32(sp + 10);
                isPut = true; isStd7 = true; totalPopBytes = 14; return true;
            case 6: // StandardGetFile(fileFilter:4, numTypes:2, typeList:4, reply:4) = 14B
                replyPtr = mem_.read32(sp + 2); typeListPtr = mem_.read32(sp + 6);
                numTypes = static_cast<int16_t>(mem_.read16(sp + 10));
                isStd7 = true; totalPopBytes = 16; return true;
            default:
                return false;
        }
    };

    int16_t sel = 0, numTypes = 0;
    uint32_t replyPtr = 0, origNamePtr = 0, promptPtr = 0, typeListPtr = 0, totalPopBytes = 0;
    bool isPut = false, isStd7 = false;
    if (!peekArgs(sel, replyPtr, origNamePtr, promptPtr, numTypes, typeListPtr, isPut, isStd7, totalPopBytes)) {
        cpu_.pop16();
        return false;
    }

    // Fast headless fallback (preserves non-blocking automated tests & CI scripts!)
    if (!isInteractiveModal() && !stdFile_.active) {
        cpu_.a[7] += totalPopBytes;
        if (!replyPtr) return true;
        if (isPut) {
            std::string fname = origNamePtr ? mem_.readPString(origNamePtr) : "";
            bool printable = !fname.empty();
            for (unsigned char c : fname) {
                if (c < 0x20u || c >= 0x7Fu || c == ':') { printable = false; break; }
            }
            if (!printable) {
                fname = appName_.empty() ? "Saved Game" : (appName_ + " Save");
                if (fname.size() > 31) fname.resize(31);
            }
            writeStdFileReply(replyPtr, true, isStd7, true, MacVFS::PREFS_DIR_ID, fname, 0);
            return true;
        }

        std::vector<uint32_t> wantedTypes;
        if (numTypes > 0 && typeListPtr) {
            int lim = std::min<int>(numTypes, 16);
            for (int i = 0; i < lim; ++i) {
                wantedTypes.push_back(mem_.read32(typeListPtr + static_cast<uint32_t>(i * 4)));
            }
        }
        auto typeMatches = [&](const MacVFS::VfsNode& n) -> bool {
            if (wantedTypes.empty()) return true;
            for (uint32_t t : wantedTypes) if (n.fileType == t) return true;
            return false;
        };
        const MacVFS::VfsNode* best = nullptr;
        for (int32_t id = 100; id < 4096; ++id) {
            const MacVFS::VfsNode* n = vfs_.findNodeById(id);
            if (!n || n->isDir || n->id == vfs_.appNodeID()) continue;
            if (!typeMatches(*n)) continue;
            if (!best) best = n;
            else if (n->userOwned && !best->userOwned) best = n;
            else if (n->userOwned == best->userOwned && n->id > best->id) best = n;
        }
        if (best) {
            writeStdFileReply(replyPtr, false, isStd7, true, best->parentId, best->name, best->fileType);
        } else {
            writeStdFileReply(replyPtr, false, isStd7, false, MacVFS::PREFS_DIR_ID, "", 0);
        }
        return true;
    }

    // Interactive Mac OS 7.5.5 Standard File Open / Save modal dialog!
    if (!stdFile_.active) {
        stdFile_ = {};
        stdFile_.active = true;
        stdFile_.sel = sel;
        stdFile_.isPut = isPut;
        stdFile_.isStd7 = isStd7;
        stdFile_.replyPtr = replyPtr;
        stdFile_.prompt = promptPtr ? mem_.readPString(promptPtr) : "";
        stdFile_.curDirId = MacVFS::PREFS_DIR_ID;
        if (numTypes > 0 && typeListPtr) {
            int lim = std::min<int>(numTypes, 16);
            for (int i = 0; i < lim; ++i) {
                stdFile_.wantedTypes.push_back(mem_.read32(typeListPtr + static_cast<uint32_t>(i * 4)));
            }
        }
        if (isPut) {
            std::string fname = origNamePtr ? mem_.readPString(origNamePtr) : "";
            bool printable = !fname.empty();
            for (unsigned char c : fname) {
                if (c < 0x20u || c >= 0x7Fu || c == ':') { printable = false; break; }
            }
            stdFile_.filename = printable ? fname : (appName_.empty() ? "Untitled" : (appName_ + " Save"));
            if (stdFile_.filename.size() > 31) stdFile_.filename.resize(31);
        }
        refreshStdFileEntries();
        // If Preferences has no matching files in GetFile, start in appDir or Root if non-empty
        if (!isPut && stdFile_.entries.empty()) {
            stdFile_.curDirId = vfs_.appDirID();
            refreshStdFileEntries();
            if (stdFile_.entries.empty()) {
                stdFile_.curDirId = MacVFS::ROOT_DIR_ID;
                refreshStdFileEntries();
            }
        }
        drawStdFileDialog();
    }

    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    int dw = 344, dh = stdFile_.isPut ? 224 : 186;
    int dl = std::max(8, (sw - dw) / 2);
    int dt = std::max(28, (sh - dh) / 2);
    MacRect hdr       = {static_cast<int16_t>(dt + 12), static_cast<int16_t>(dl + 14),
                         static_cast<int16_t>(dt + 30), static_cast<int16_t>(dl + 230)};
    MacRect listR     = {static_cast<int16_t>(dt + 36), static_cast<int16_t>(dl + 14),
                         static_cast<int16_t>(dt + 150), static_cast<int16_t>(dl + 230)};
    MacRect upBtn     = {static_cast<int16_t>(dt + 40), static_cast<int16_t>(dl + 244),
                         static_cast<int16_t>(dt + 60), static_cast<int16_t>(dl + 330)};
    MacRect cancelBtn = {static_cast<int16_t>(dt + 96), static_cast<int16_t>(dl + 244),
                         static_cast<int16_t>(dt + 116), static_cast<int16_t>(dl + 330)};
    MacRect okBtn     = {static_cast<int16_t>(dt + 126), static_cast<int16_t>(dl + 244),
                         static_cast<int16_t>(dt + 146), static_cast<int16_t>(dl + 330)};

    auto navigateUp = [&]() {
        if (stdFile_.curDirId == MacVFS::ROOT_DIR_ID) return;
        const MacVFS::VfsNode* cur = vfs_.findNodeById(stdFile_.curDirId);
        if (cur && cur->parentId >= MacVFS::ROOT_DIR_ID) {
            stdFile_.curDirId = cur->parentId;
            stdFile_.selectedIdx = 0;
            stdFile_.scrollTop = 0;
            refreshStdFileEntries();
        }
    };

    bool finished = false;
    bool accepted = false;
    std::string chosenName;
    uint32_t chosenType = 0;

    auto tryConfirm = [&]() {
        bool validSel = (stdFile_.selectedIdx >= 0 &&
                         stdFile_.selectedIdx < static_cast<int>(stdFile_.entries.size()));
        if (!stdFile_.isPut) {
            if (!validSel) return;
            const auto& e = stdFile_.entries[static_cast<size_t>(stdFile_.selectedIdx)];
            if (e.isDir) {
                stdFile_.curDirId = e.nodeId;
                stdFile_.selectedIdx = 0;
                stdFile_.scrollTop = 0;
                refreshStdFileEntries();
                return;
            }
            chosenName = e.name;
            chosenType = e.fileType;
            accepted = true;
            finished = true;
        } else {
            if (validSel && stdFile_.entries[static_cast<size_t>(stdFile_.selectedIdx)].isDir &&
                stdFile_.filename.empty()) {
                stdFile_.curDirId = stdFile_.entries[static_cast<size_t>(stdFile_.selectedIdx)].nodeId;
                stdFile_.selectedIdx = 0;
                stdFile_.scrollTop = 0;
                refreshStdFileEntries();
                return;
            }
            if (!stdFile_.filename.empty()) {
                chosenName = stdFile_.filename;
                accepted = true;
                finished = true;
            }
        }
    };

    while (!events_.empty() && !finished) {
        MacEvent ev = events_.front();
        events_.pop_front();
        if (ev.what == MacEventWhat::keyDown) {
            uint8_t ch = static_cast<uint8_t>(ev.message & 0xFFu);
            if (ch == 0x1B) { // Esc -> Cancel
                accepted = false;
                finished = true;
            } else if (ch == '\r' || ch == '\n' || ch == 0x03) { // Return/Enter -> Save/Open
                tryConfirm();
            } else if (ch == 0x1E) { // Up arrow
                if (stdFile_.selectedIdx > 0) {
                    stdFile_.selectedIdx--;
                    if (stdFile_.selectedIdx < stdFile_.scrollTop) stdFile_.scrollTop = stdFile_.selectedIdx;
                    stdFile_.needsRedraw = true;
                }
            } else if (ch == 0x1F) { // Down arrow
                if (stdFile_.selectedIdx + 1 < static_cast<int>(stdFile_.entries.size())) {
                    stdFile_.selectedIdx++;
                    if (stdFile_.selectedIdx >= stdFile_.scrollTop + 7) stdFile_.scrollTop = stdFile_.selectedIdx - 6;
                    stdFile_.needsRedraw = true;
                }
            } else if (stdFile_.isPut && (ch == 0x08 || ch == 0x7F)) { // Backspace
                if (!stdFile_.filename.empty()) {
                    stdFile_.filename.pop_back();
                    stdFile_.needsRedraw = true;
                }
            } else if (stdFile_.isPut && ch >= 0x20u && ch < 0x7Fu && ch != ':') {
                if (stdFile_.filename.size() < 31) {
                    stdFile_.filename.push_back(static_cast<char>(ch));
                    stdFile_.needsRedraw = true;
                }
            }
        } else if (ev.what == MacEventWhat::mouseDown) {
            int gx = ev.where.h, gy = ev.where.v;
            if (cancelBtn.contains(gx, gy)) {
                accepted = false;
                finished = true;
            } else if (okBtn.contains(gx, gy)) {
                tryConfirm();
            } else if (upBtn.contains(gx, gy) || hdr.contains(gx, gy)) {
                navigateUp();
            } else if (listR.contains(gx, gy)) {
                int row = (gy - listR.top - 1) / 16;
                int idx = stdFile_.scrollTop + row;
                if (row >= 0 && row < 7 && idx >= 0 && idx < static_cast<int>(stdFile_.entries.size())) {
                    bool isDoubleClick = (idx == stdFile_.lastClickIdx && (ticks_ - stdFile_.lastClickTick) <= 30);
                    stdFile_.selectedIdx = idx;
                    stdFile_.lastClickIdx = idx;
                    stdFile_.lastClickTick = ticks_;
                    const auto& e = stdFile_.entries[static_cast<size_t>(idx)];
                    if (stdFile_.isPut && !e.isDir) {
                        stdFile_.filename = e.name;
                    }
                    stdFile_.needsRedraw = true;
                    if (isDoubleClick) {
                        if (e.isDir) {
                            stdFile_.curDirId = e.nodeId;
                            stdFile_.selectedIdx = 0;
                            stdFile_.scrollTop = 0;
                            refreshStdFileEntries();
                        } else if (!stdFile_.isPut) {
                            chosenName = e.name;
                            chosenType = e.fileType;
                            accepted = true;
                            finished = true;
                        }
                    }
                }
            }
        }
    }

    if (!finished) {
        if (stdFile_.needsRedraw) drawStdFileDialog();
        cpu_.pc = (cpu_.pc - 2) & 0x00FFFFFFu;
        idleYieldFrame_ = true;
        cpu_.requestYield();
        return true;
    }

    int32_t finalDir = stdFile_.curDirId;
    uint32_t finalReply = stdFile_.replyPtr;
    bool finalPut = stdFile_.isPut;
    bool finalStd7 = stdFile_.isStd7;
    stdFile_.active = false;
    redrawDesktopAndWindows();

    cpu_.a[7] += totalPopBytes;
    writeStdFileReply(finalReply, finalPut, finalStd7, accepted, finalDir, chosenName, chosenType);
    return true;
}

bool Toolbox::handleTEDispatch() {
    int16_t sel = static_cast<int16_t>(cpu_.pop16());
    switch (sel) {
        case 0x0009: { // TEGetHeight(endLine:4, startLine:4, hTE:4) -> long(4)
            uint32_t hTE = cpu_.pop32() & 0x00FFFFFFu;
            int32_t startLine = static_cast<int32_t>(cpu_.pop32());
            int32_t endLine   = static_cast<int32_t>(cpu_.pop32());
            int32_t lh = 14;
            if (uint32_t te = hTE ? mem_.derefHandle(hTE) : 0) {
                int16_t v = static_cast<int16_t>(mem_.read16(te + 24));
                if (v > 0) lh = v;
            }
            int32_t lines = std::max<int32_t>(1, endLine - startLine + 1);
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(lines * lh));
            return true;
        }
        case 0x000B: { // TEUseStyleScrap(rangeStart:4, rangeEnd:4, newStyles:4, redraw:2, hTE:4) -> void (18B)
            cpu_.pop32(); // hTE
            cpu_.pop16(); // redraw
            cpu_.pop32(); // newStyles
            cpu_.pop32(); // rangeEnd
            cpu_.pop32(); // rangeStart
            return true;
        }
        case 0x0007: { // TEStyleInsert(text:4, length:4, hST:4, hTE:4) -> void (16B)
            uint32_t hTE = cpu_.pop32() & 0x00FFFFFFu;
            cpu_.pop32(); // hST
            uint32_t len = cpu_.pop32();
            uint32_t ptr = cpu_.pop32() & 0x00FFFFFFu;
            if (uint32_t te = hTE ? mem_.derefHandle(hTE) : 0) {
                uint32_t safeLen = std::min<uint32_t>(len, 32767u);
                std::string ins(safeLen, '\0');
                if (ptr && safeLen > 0 && ptr + safeLen <= RAM_SIZE) mem_.readBytes(ptr, ins.data(), safeLen);
                std::string text = teReadText(hTE);
                size_t a = std::min<size_t>(mem_.read16(te + 32), text.size());
                size_t b = std::min<size_t>(mem_.read16(te + 34), text.size());
                if (b > a) text.erase(a, b - a);
                text.insert(a, ins);
                teWriteText(hTE, text);
                if (uint32_t te2 = mem_.derefHandle(hTE)) {
                    mem_.write16(te2 + 32, static_cast<uint16_t>(a + ins.size()));
                    mem_.write16(te2 + 34, static_cast<uint16_t>(a + ins.size()));
                }
                teDraw(hTE, nullptr);
            }
            return true;
        }
        case 0x0003: { // TESetStyle(mode:2, newStyle:4, redraw:2, hTE:4) -> void (12B)
            cpu_.a[7] += 12;
            return true;
        }
        default:
            return false;
    }
}

std::string Toolbox::teReadText(uint32_t hTE) const {
    uint32_t te = hTE ? mem_.derefHandle(hTE & 0x00FFFFFFu) : 0;
    if (!te) return {};
    uint32_t txtH = mem_.read32(te + 62) & 0x00FFFFFFu;
    uint16_t len  = mem_.read16(te + 60);
    if (!txtH || len == 0) return {};
    uint32_t tp = mem_.derefHandle(txtH);
    uint32_t sz = mem_.getHandleSize(txtH);
    uint32_t n = std::min<uint32_t>(len, sz);
    if (!tp || n == 0) return {};
    std::string out(n, '\0');
    mem_.readBytes(tp, out.data(), n);
    return out;
}

void Toolbox::teWriteText(uint32_t hTE, const std::string& text) {
    uint32_t te = hTE ? mem_.derefHandle(hTE & 0x00FFFFFFu) : 0;
    if (!te) return;
    uint32_t txtH = mem_.read32(te + 62) & 0x00FFFFFFu;
    if (!txtH) {
        txtH = mem_.newHandle(0, true);
        te = mem_.derefHandle(hTE & 0x00FFFFFFu);
        if (!te || !txtH) return;
        mem_.write32(te + 62, txtH);
    }
    uint32_t n = static_cast<uint32_t>(std::min<size_t>(text.size(), 32767u));
    if (mem_.setHandleSize(txtH, n)) {
        uint32_t tp = mem_.derefHandle(txtH);
        if (tp && n > 0) mem_.writeBytes(tp, text.data(), n);
        te = mem_.derefHandle(hTE & 0x00FFFFFFu);
        if (te) {
            mem_.write16(te + 60, static_cast<uint16_t>(n));
            auto lines = teLayoutLines(hTE, text);
            mem_.write16(te + 94, static_cast<uint16_t>(std::max<size_t>(1, lines.size())));
        }
    }
}

std::vector<Toolbox::TELine> Toolbox::teLayoutLines(uint32_t hTE, const std::string& text) const {
    std::vector<TELine> lines;
    uint32_t te = hTE ? mem_.derefHandle(hTE & 0x00FFFFFFu) : 0;
    if (!te) return lines;
    MacRect dest = mem_.readRect(te + 0);
    int16_t lh = static_cast<int16_t>(mem_.read16(te + 24));
    if (lh <= 0) lh = 14;
    int16_t font = static_cast<int16_t>(mem_.read16(te + 74));
    int maxW = std::max(16, dest.width());

    size_t pos = 0;
    int16_t curY = dest.top;
    while (pos <= text.size()) {
        size_t start = pos;
        size_t end = start;
        size_t lastSp = std::string::npos;
        while (end < text.size() && text[end] != '\r' && text[end] != '\n') {
            if (text[end] == ' ') lastSp = end;
            int w = BitmapFonts::stringWidth(font, text.substr(start, end - start + 1));
            if (w > maxW && end > start) {
                if (lastSp != std::string::npos && lastSp > start) end = lastSp;
                break;
            }
            ++end;
        }
        lines.push_back({start, end, curY});
        curY = static_cast<int16_t>(curY + lh);
        if (end >= text.size()) break;
        if (text[end] == '\r' || text[end] == '\n') {
            pos = end + 1;
            if (pos == text.size()) {
                lines.push_back({pos, pos, curY});
                break;
            }
        } else {
            pos = (text[end] == ' ') ? (end + 1) : end;
        }
    }
    if (lines.empty()) lines.push_back({0, 0, dest.top});
    return lines;
}

int16_t Toolbox::tePointToOffset(uint32_t hTE, MacPoint localPt) const {
    uint32_t te = hTE ? mem_.derefHandle(hTE & 0x00FFFFFFu) : 0;
    if (!te) return 0;
    std::string text = teReadText(hTE);
    auto lines = teLayoutLines(hTE, text);
    if (lines.empty()) return 0;

    MacRect dest = mem_.readRect(te + 0);
    int16_t lh = static_cast<int16_t>(mem_.read16(te + 24));
    if (lh <= 0) lh = 14;
    int16_t font = static_cast<int16_t>(mem_.read16(te + 74));
    int16_t just = static_cast<int16_t>(mem_.read16(te + 58));

    int lineIdx = 0;
    if (localPt.v <= lines.front().yTop) {
        lineIdx = 0;
    } else if (localPt.v >= lines.back().yTop + lh) {
        lineIdx = static_cast<int>(lines.size()) - 1;
    } else {
        lineIdx = std::clamp<int>((localPt.v - dest.top) / lh, 0, static_cast<int>(lines.size()) - 1);
    }

    const TELine& ln = lines[static_cast<size_t>(lineIdx)];
    std::string sub = text.substr(ln.start, ln.end - ln.start);
    int lw = BitmapFonts::stringWidth(font, sub);
    int x0 = dest.left;
    if (just == 1) x0 = dest.left + std::max(0, (dest.width() - lw) / 2);
    else if (just == -1) x0 = dest.right - lw;

    int relX = localPt.h - x0;
    if (relX <= 0) return static_cast<int16_t>(ln.start);
    int prevW = 0;
    for (size_t i = 0; i < sub.size(); ++i) {
        int curW = BitmapFonts::stringWidth(font, sub.substr(0, i + 1));
        int mid = (prevW + curW) / 2;
        if (relX < mid) return static_cast<int16_t>(ln.start + i);
        prevW = curW;
    }
    return static_cast<int16_t>(ln.end);
}

void Toolbox::teDraw(uint32_t hTE, const MacRect* updateRect) {
    uint32_t te = hTE ? mem_.derefHandle(hTE & 0x00FFFFFFu) : 0;
    if (!te) return;
    uint32_t port = mem_.read32(te + 82) & 0x00FFFFFFu;
    if (!port) port = currentPort_;

    PortSurface savedSurf = qd_.targetSurface();
    GrafState saved = qd_.state();
    if (port) syncQuickDrawFromPort(port);

    MacRect dest = mem_.readRect(te + 0);
    MacRect view = mem_.readRect(te + 8);
    MacRect clipLocal = view;
    if (updateRect && !updateRect->empty()) {
        clipLocal.left   = std::max(clipLocal.left, updateRect->left);
        clipLocal.top    = std::max(clipLocal.top, updateRect->top);
        clipLocal.right  = std::min(clipLocal.right, updateRect->right);
        clipLocal.bottom = std::min(clipLocal.bottom, updateRect->bottom);
    }
    if (!clipLocal.empty()) {
        MacPoint orig = qd_.state().origin;
        MacRect clipGlobal = {
            static_cast<int16_t>(clipLocal.top + orig.v),
            static_cast<int16_t>(clipLocal.left + orig.h),
            static_cast<int16_t>(clipLocal.bottom + orig.v),
            static_cast<int16_t>(clipLocal.right + orig.h)
        };
        qd_.setClipRect(clipGlobal);
        qd_.penNormal();
        qd_.setForeColor({0, 0, 0});
        qd_.setBackColor({255, 255, 255});
        qd_.fillRect(clipLocal, QuickDraw::PAT_WHITE);

        std::string text = teReadText(hTE);
        auto lines = teLayoutLines(hTE, text);
        int16_t lh = static_cast<int16_t>(mem_.read16(te + 24));
        if (lh <= 0) lh = 14;
        int16_t asc = static_cast<int16_t>(mem_.read16(te + 26));
        if (asc <= 0) asc = 11;
        int16_t font = static_cast<int16_t>(mem_.read16(te + 74));
        int16_t just = static_cast<int16_t>(mem_.read16(te + 58));
        size_t selStart = std::min<size_t>(mem_.read16(te + 32), text.size());
        size_t selEnd   = std::min<size_t>(mem_.read16(te + 34), text.size());
        bool active     = (mem_.read16(te + 36) != 0);
        if (selStart > selEnd) std::swap(selStart, selEnd);

        qd_.state().txFont = font;
        qd_.state().txMode = srcOr;

        for (const auto& ln : lines) {
            std::string sub = text.substr(ln.start, ln.end - ln.start);
            int lw = BitmapFonts::stringWidth(font, sub);
            int x0 = dest.left;
            if (just == 1) x0 = dest.left + std::max(0, (dest.width() - lw) / 2);
            else if (just == -1) x0 = dest.right - lw;

            bool hasSelOnLine = (selEnd > selStart) && (selStart < ln.end || (selStart == ln.end && selEnd > ln.end)) &&
                                (selEnd > ln.start);
            MacRect selR{};
            if (hasSelOnLine) {
                size_t c0 = (selStart > ln.start) ? (selStart - ln.start) : 0;
                size_t c1 = (selEnd < ln.end) ? (selEnd - ln.start) : sub.size();
                int sx0 = x0 + BitmapFonts::stringWidth(font, sub.substr(0, c0));
                int sx1 = x0 + BitmapFonts::stringWidth(font, sub.substr(0, c1));
                if (selEnd > ln.end) sx1 = std::max(sx1 + 4, static_cast<int>(dest.right));
                selR = {ln.yTop, static_cast<int16_t>(sx0), static_cast<int16_t>(ln.yTop + lh), static_cast<int16_t>(sx1)};
                if (qd_.colorMode() && !selR.empty()) {
                    // Authentic Mac OS 7.5.5 soft blue selection highlight!
                    qd_.fillRectRGB(selR, {176, 210, 255});
                }
            }

            if (!sub.empty()) {
                qd_.setForeColor({0, 0, 0});
                qd_.drawStringAt(static_cast<int16_t>(x0), static_cast<int16_t>(ln.yTop + asc), sub);
            }

            if (hasSelOnLine && !qd_.colorMode() && !selR.empty()) {
                qd_.invertRect(selR);
            } else if (selStart == selEnd && active && selStart >= ln.start && selStart <= ln.end) {
                int cx = x0 + BitmapFonts::stringWidth(font, sub.substr(0, selStart - ln.start));
                qd_.moveTo(static_cast<int16_t>(cx), ln.yTop);
                qd_.lineTo(static_cast<int16_t>(cx), static_cast<int16_t>(ln.yTop + lh - 1));
            }
        }
        mem_.markDisplayDirty();
    }

    qd_.state() = saved;
    qd_.setTargetSurface(savedSurf);
}

// ============================================================================
// Sprint 4: Real 68k WDEF Execution, Full Font Manager, Multi-Flavor Scrap,
// AppleEvents Core, Notification Manager, and Color Picker (_Pack12 / 0xAA80)
// ============================================================================

void Toolbox::syncWindowRecordToRam(const HLEWindow& w) {
    if (!w.ptr || w.ptr + 156u > RAM_SIZE) return;
    mem_.write8(w.ptr + 110, w.visible ? 1 : 0);
    mem_.write8(w.ptr + 111, w.hilited ? 1 : 0);
    mem_.write8(w.ptr + 112, w.hasGoAway ? 1 : 0);
    bool hasZoom = ((w.procID & 0x000Fu) == 8 || (w.procID & 0x000Fu) == 12);
    mem_.write8(w.ptr + 113, hasZoom ? 1 : 0);
    if (w.titleHandle) {
        size_t tlen = std::min<size_t>(w.title.size(), 255u);
        if (mem_.setHandleSize(w.titleHandle, static_cast<uint32_t>(tlen + 1u))) {
            uint32_t tp = mem_.derefHandle(w.titleHandle);
            if (tp) mem_.writePString(tp, w.title, 255);
        }
        mem_.write32(w.ptr + 134, w.titleHandle);
    }
    int16_t tw = static_cast<int16_t>(BitmapFonts::stringWidth(FONT_CHICAGO, w.title));
    mem_.write16(w.ptr + 138, static_cast<uint16_t>(tw));
    mem_.write32(w.ptr + 152, w.refCon);
}

void Toolbox::syncWindowRegionsFromWDEF(HLEWindow& w) {
    if (!w.ptr || w.ptr + 126u > RAM_SIZE) return;
    uint32_t contH = mem_.read32(w.ptr + 118);
    if (contH) {
        MacRect cr = regionToRect(contH);
        if (!cr.empty() && cr.width() <= 4096 && cr.height() <= 4096) {
            w.contentRect = cr;
        }
    }
}

void Toolbox::initWindowDefProc(HLEWindow& w) {
    if (!w.ptr) return;
    w.titleHandle = mem_.newHandle(static_cast<uint32_t>(std::min<size_t>(w.title.size(), 255u) + 1u), true);
    syncWindowRecordToRam(w);

    int16_t wdefID = static_cast<int16_t>((static_cast<uint16_t>(w.procID) >> 4) & 0x0FFFu);
    bool shouldLoad = (wdefID != 0) || (findAppResource(fourCC("WDEF"), 0) != nullptr);
    if (shouldLoad) {
        uint32_t wh = loadResourceHandle(fourCC("WDEF"), wdefID);
        if (wh) {
            uint32_t codeAddr = mem_.derefHandle(wh) & 0x00FFFFFFu;
            uint32_t sz = mem_.getHandleSize(wh);
            if (codeAddr >= 0x000400u && codeAddr < RAM_SIZE && sz >= 2 && mem_.read16(codeAddr) != 0) {
                w.wdefHandle = wh;
                w.wdefFailed = false;
                uint32_t encodedDef = (static_cast<uint32_t>(w.procID & 0x000Fu) << 24) | (wh & 0x00FFFFFFu);
                mem_.write32(w.ptr + 126, encodedDef);
                bool okNew = false;
                callWindowDefProc(w, 3 /*wNew*/, 0, &okNew);
                if (okNew && !w.wdefFailed) {
                    callWindowDefProc(w, 2 /*wCalcRgns*/, 0);
                }
            }
        }
    }
}

int32_t Toolbox::callWindowDefProc(HLEWindow& w, int16_t message, uint32_t param, bool* okOut) {
    if (okOut) *okOut = false;
    if (!w.wdefHandle || w.wdefFailed || !wdefFinishTramp_ || wdefDepth_ >= 4 || cpu_.halted) return 0;
    uint32_t codeAddr = mem_.derefHandle(w.wdefHandle) & 0x00FFFFFFu;
    if (codeAddr < 0x000400u || codeAddr + 2u > RAM_SIZE || mem_.read16(codeAddr) == 0 ||
        cpu_.a[7] < 0x000800u || cpu_.a[7] > RAM_SIZE - 64u) {
        w.wdefFailed = true;
        return 0;
    }

    syncWindowRecordToRam(w);

    uint32_t savedD[8], savedA[8];
    for (int i = 0; i < 8; ++i) { savedD[i] = cpu_.d[i]; savedA[i] = cpu_.a[i]; }
    uint32_t savedPC = cpu_.pc;
    uint16_t savedSR = cpu_.sr;
    bool savedYield  = cpu_.yieldRequested;
    bool savedIdle   = idleYieldFrame_;
    bool savedHalted = cpu_.halted;
    std::string savedErr = cpu_.lastError;
    uint32_t savedTrampRet = trampolineReturnPC_;
    uint32_t savedPort = currentPort_;
    uint32_t savedCurrentA5 = mem_.read32(lm::CurrentA5);
    PortSurface savedSurf = qd_.targetSurface();
    GrafState savedQD = qd_.state();

    if (cpu_.a[5] == 0 && savedCurrentA5) cpu_.a[5] = savedCurrentA5;
    if (cpu_.a[5]) mem_.write32(lm::CurrentA5, cpu_.a[5]);

    if (screenPort_) {
        mem_.write32(0x09DE, screenPort_); // lm::WMgrPort
        currentPort_ = screenPort_;
        if (qdGlobalsPtr_) mem_.write32(qdGlobalsPtr_, currentPort_);
        qd_.clearTargetSurface();
        syncQuickDrawFromPort(currentPort_);
        qd_.resetClip();
        qd_.setOrigin(0, 0);
    }

    int16_t varCode = static_cast<int16_t>(w.procID & 0x000Fu);
    cpu_.push32(0);                               // LongInt result slot
    cpu_.push16(static_cast<uint16_t>(varCode));  // varCode
    cpu_.push32(w.ptr);                           // theWindow
    cpu_.push16(static_cast<uint16_t>(message));  // message
    cpu_.push32(param);                           // param
    cpu_.push32(wdefFinishTramp_);                // return -> 0xAE77

    cpu_.pc = codeAddr;
    cpu_.yieldRequested = false;
    cpu_.lastError.clear();
    wdefDepth_++;
    bool prevReturned = wdefReturned_;
    wdefReturned_ = false;

    int budget = 250000;
    while (!wdefReturned_ && !cpu_.halted && budget > 0) {
        int ran = cpu_.run(std::min(budget, 8192));
        budget -= ran;
        if (ran == 0) break;
    }

    bool ok = wdefReturned_ && !cpu_.halted && cpu_.lastError.empty();
    int32_t result = ok ? static_cast<int32_t>(cpu_.pop32()) : 0;
    if (!ok) {
        w.wdefFailed = true;
    }

    wdefReturned_ = prevReturned;
    wdefDepth_--;

    for (int i = 0; i < 8; ++i) { cpu_.d[i] = savedD[i]; cpu_.a[i] = savedA[i]; }
    cpu_.pc = savedPC;
    cpu_.sr = savedSR;
    cpu_.yieldRequested = savedYield;
    idleYieldFrame_ = savedIdle;
    cpu_.halted = savedHalted;
    cpu_.lastError = savedErr;
    trampolineReturnPC_ = savedTrampRet;
    mem_.write32(lm::CurrentA5, savedCurrentA5);
    currentPort_ = savedPort;
    if (qdGlobalsPtr_ && currentPort_) mem_.write32(qdGlobalsPtr_, currentPort_);
    qd_.setTargetSurface(savedSurf);
    qd_.state() = savedQD;
    if (currentPort_) syncQuickDrawFromPort(currentPort_);

    if (ok && message == 2 /*wCalcRgns*/) {
        syncWindowRegionsFromWDEF(w);
    }
    if (ok && (message == 0 || message == 5 || message == 6)) {
        mem_.markDisplayDirty();
    }
    if (okOut) *okOut = ok;
    return result;
}

// --- Full Mac OS 7.5.5 Font Manager helpers ---
namespace {
struct StandardMacFontEntry {
    int16_t id;
    const char* name;
    int16_t naturalSize;
};
constexpr StandardMacFontEntry kStdMacFonts[] = {
    { 0,  "Chicago",       12 },
    { 2,  "New York",      12 },
    { 3,  "Geneva",        12 },
    { 4,  "Monaco",         9 },
    { 5,  "Venice",        14 },
    { 6,  "London",        18 },
    { 7,  "Athens",        18 },
    { 8,  "San Francisco", 18 },
    { 9,  "Toronto",       12 },
    { 11, "Cairo",         18 },
    { 12, "Los Angeles",   12 },
    { 20, "Times",         12 },
    { 21, "Helvetica",     12 },
    { 22, "Courier",       12 },
    { 23, "Symbol",        12 },
    { 24, "Mobile",        12 },
};

bool iequalsAscii(const std::string& a, const char* b) {
    size_t blen = std::strlen(b);
    if (a.size() != blen) return false;
    for (size_t i = 0; i < blen; ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}
} // namespace

int16_t Toolbox::resolveFontNum(const std::string& name) const {
    if (name.empty()) return 0;
    for (const auto& f : kStdMacFonts) {
        if (iequalsAscii(name, f.name)) return f.id;
    }
    if (const ResourceFork* rf = vfs_.appResourceFork()) {
        if (const ResourceEntry* fond = rf->findNamedIgnoreCase(fourCC("FOND"), name)) {
            return fond->id;
        }
    }
    return 0; // Inside Macintosh: GetFNum returns 0 if font name is not found
}

std::string Toolbox::resolveFontName(int16_t fontNum) const {
    if (fontNum == FONT_APPL) fontNum = FONT_GENEVA;
    for (const auto& f : kStdMacFonts) {
        if (f.id == fontNum) return f.name;
    }
    if (const ResourceFork* rf = vfs_.appResourceFork()) {
        if (const ResourceEntry* fond = rf->find(fourCC("FOND"), fontNum)) {
            if (!fond->name.empty()) return fond->name;
        }
    }
    return ""; // Inside Macintosh: GetFontName returns empty string if unknown
}

bool Toolbox::isRealFont(int16_t fontNum, int16_t size) const {
    if (size <= 0) return false;
    if (fontNum == FONT_APPL) fontNum = FONT_GENEVA;
    int16_t resId = static_cast<int16_t>((fontNum << 7) | (size & 0x7F));
    if (findAppResource(fourCC("NFNT"), resId) || findAppResource(fourCC("FONT"), resId) ||
        findAppResource(fourCC("sfnt"), fontNum)) {
        return true;
    }
    if (fontNum == FONT_CHICAGO) return (size == 12);
    if (fontNum == FONT_MONACO)  return (size == 9 || size == 12);
    if (fontNum == FONT_GENEVA || fontNum == 2 || fontNum == 20 || fontNum == 21 ||
        fontNum == 22 || fontNum == 23) {
        return (size == 9 || size == 10 || size == 12 || size == 14 || size == 18 || size == 24);
    }
    for (const auto& f : kStdMacFonts) {
        if (f.id == fontNum) return (size == f.naturalSize);
    }
    return false;
}

int Toolbox::measureCharWidth(int16_t font, int16_t size, uint8_t face, uint8_t ch) const {
    int16_t mapped = font;
    int16_t natSize = 12;
    if (font == FONT_MONACO || font == 22 /*Courier*/) {
        mapped = FONT_MONACO;
        natSize = (font == FONT_MONACO) ? 9 : 12;
    } else if (font == FONT_CHICAGO) {
        mapped = FONT_CHICAGO;
        natSize = 12;
    } else {
        mapped = FONT_GENEVA;
        natSize = 12;
    }
    int baseW = BitmapFonts::charWidth(mapped, ch, 0);
    int effSize = (size > 0) ? size : natSize;
    int w = baseW;
    if (!fScaleDisable_ && effSize != natSize) {
        w = std::max(1, (baseW * effSize + natSize / 2) / natSize);
    }
    if (face & 0x01u) w += 1; // Bold
    if (face & 0x08u) w += 2; // Outline
    if (face & 0x10u) w += (face & 0x08u) ? 1 : 2; // Shadow
    if (face & 0x20u) w = std::max(1, w - 1); // Condense
    if (face & 0x40u) w += 1; // Extend
    return w;
}

int Toolbox::measureTextWidth(int16_t font, int16_t size, uint8_t face, const uint8_t* bytes, size_t len) const {
    int total = 0;
    for (size_t i = 0; i < len; ++i) {
        total += measureCharWidth(font, size, face, bytes[i]);
    }
    return total;
}

void Toolbox::computeFontInfo(int16_t font, int16_t size, uint8_t face,
                              int16_t& ascent, int16_t& descent, int16_t& widMax, int16_t& leading) const {
    int16_t mapped = (font == FONT_MONACO || font == 22) ? FONT_MONACO
                   : (font == FONT_CHICAGO ? FONT_CHICAGO : FONT_GENEVA);
    int16_t natSize = (mapped == FONT_MONACO) ? 9 : 12;
    int effSize = (size > 0) ? size : natSize;

    int baseAsc  = BitmapFonts::fontAscent(mapped);
    int baseDesc = BitmapFonts::fontDescent(mapped);
    int baseLead = 2;
    if (!fScaleDisable_ && effSize != natSize) {
        baseAsc  = std::max(1, (baseAsc * effSize + natSize / 2) / natSize);
        baseDesc = std::max(1, (baseDesc * effSize + natSize / 2) / natSize);
        baseLead = std::max(1, (baseLead * effSize + natSize / 2) / natSize);
    }
    if (face & 0x08u) { baseAsc += 1; baseDesc += 1; } // Outline
    if (face & 0x10u) { baseDesc += 1; }               // Shadow
    if ((face & 0x04u) && baseDesc < 2) { baseDesc = 2; } // Underline

    int maxW = 1;
    for (int ch = 32; ch <= 126; ++ch) {
        int cw = measureCharWidth(font, size, face, static_cast<uint8_t>(ch));
        if (cw > maxW) maxW = cw;
    }
    if (face & 0x02u) maxW += 2; // Italic slant overhang in widMax (Inside Macintosh)

    ascent  = static_cast<int16_t>(baseAsc);
    descent = static_cast<int16_t>(baseDesc);
    widMax  = static_cast<int16_t>(maxW);
    leading = static_cast<int16_t>(baseLead);
}

// --- Multi-Flavor Scrap Manager helpers ---
void Toolbox::syncHostClipboardToScrap() {
    std::string hostText = getHostClipboardText();
    if (hostText == lastSyncedHostClip_) return;
    lastSyncedHostClip_ = hostText;
    std::vector<uint8_t> macBytes;
    macBytes.reserve(hostText.size());
    for (size_t i = 0; i < hostText.size(); ++i) {
        char ch = hostText[i];
        if (ch == '\r') {
            if (i + 1 < hostText.size() && hostText[i + 1] == '\n') ++i;
            macBytes.push_back(static_cast<uint8_t>('\r'));
        } else if (ch == '\n') {
            macBytes.push_back(static_cast<uint8_t>('\r'));
        } else {
            macBytes.push_back(static_cast<uint8_t>(ch));
        }
    }
    auto& targetList = (scrapState_ > 0) ? scrapEntries_ : unloadedScrapEntries_;
    bool found = false;
    for (auto& e : targetList) {
        if (e.type == fourCC("TEXT")) {
            e.data = macBytes;
            found = true;
            break;
        }
    }
    if (!found && !macBytes.empty()) {
        targetList.push_back({fourCC("TEXT"), std::move(macBytes)});
    }
    scrapCount_++;
}

void Toolbox::rebuildScrapHandle() {
    std::vector<uint8_t> blob;
    for (const auto& e : scrapEntries_) {
        uint32_t len = static_cast<uint32_t>(e.data.size());
        blob.push_back(static_cast<uint8_t>((e.type >> 24) & 0xFF));
        blob.push_back(static_cast<uint8_t>((e.type >> 16) & 0xFF));
        blob.push_back(static_cast<uint8_t>((e.type >> 8) & 0xFF));
        blob.push_back(static_cast<uint8_t>(e.type & 0xFF));
        blob.push_back(static_cast<uint8_t>((len >> 24) & 0xFF));
        blob.push_back(static_cast<uint8_t>((len >> 16) & 0xFF));
        blob.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
        blob.push_back(static_cast<uint8_t>(len & 0xFF));
        blob.insert(blob.end(), e.data.begin(), e.data.end());
        if (len & 1u) blob.push_back(0);
    }
    if (!scrapHandle_) {
        scrapHandle_ = mem_.newHandle(static_cast<uint32_t>(blob.size()), true);
    } else {
        mem_.setHandleSize(scrapHandle_, static_cast<uint32_t>(blob.size()));
    }
    uint32_t p = scrapHandle_ ? mem_.derefHandle(scrapHandle_) : 0;
    if (p && !blob.empty()) {
        mem_.writeBytes(p, blob.data(), blob.size());
    }
}

// --- AppleEvents Core helpers ---
uint32_t Toolbox::createAEDescHandle(const AEDescStore& store) {
    uint32_t sz = static_cast<uint32_t>(std::max<size_t>(4u, store.rawData.size()));
    uint32_t h = mem_.newHandle(sz, true);
    if (!h) return 0;
    if (!store.rawData.empty()) {
        uint32_t p = mem_.derefHandle(h);
        if (p) mem_.writeBytes(p, store.rawData.data(), store.rawData.size());
    }
    aeDescs_[h & 0x00FFFFFFu] = store;
    return h;
}

void Toolbox::disposeAEDescRecursive(uint32_t h) {
    uint32_t key = h & 0x00FFFFFFu;
    auto it = aeDescs_.find(key);
    if (it != aeDescs_.end()) {
        auto items = std::move(it->second.items);
        auto attrs = std::move(it->second.attrs);
        aeDescs_.erase(it);
        for (const auto& item : items) {
            if (item.childHandle) disposeAEDescRecursive(item.childHandle);
        }
        for (const auto& item : attrs) {
            if (item.childHandle) disposeAEDescRecursive(item.childHandle);
        }
    }
    if (key) mem_.disposeHandle(key);
}

uint32_t Toolbox::cloneAEDescHandle(uint32_t h) {
    auto it = aeDescs_.find(h & 0x00FFFFFFu);
    if (it == aeDescs_.end()) return 0;
    AEDescStore copy = it->second; // copy first: recursive inserts may rehash aeDescs_
    for (auto& item : copy.items) {
        if (item.childHandle) item.childHandle = cloneAEDescHandle(item.childHandle);
    }
    for (auto& item : copy.attrs) {
        if (item.childHandle) item.childHandle = cloneAEDescHandle(item.childHandle);
    }
    return createAEDescHandle(copy);
}

bool Toolbox::readAEDescItem(uint32_t descPtr, AEDescItem& out) {
    out = AEDescItem{};
    descPtr &= 0x00FFFFFFu;
    if (!descPtr || descPtr + 8u > RAM_SIZE) return false;
    out.descType = mem_.read32(descPtr);
    uint32_t h = mem_.read32(descPtr + 4) & 0x00FFFFFFu;
    if (!h) return true;
    auto it = aeDescs_.find(h);
    if (it != aeDescs_.end()) {
        if (it->second.isList || it->second.isRecord) {
            out.childHandle = cloneAEDescHandle(h);
            return true;
        }
        out.data = it->second.rawData;
        // Honour in-place guest edits of the descriptor's data handle (**dataHandle)
        uint32_t p = mem_.derefHandle(h);
        size_t n = out.data.size();
        if (p && n && p + n <= RAM_SIZE && mem_.getHandleSize(h) >= n) mem_.readBytes(p, out.data.data(), n);
        return true;
    }
    // Guest-built descriptor (dataHandle from NewHandle/PtrToHand): snapshot its bytes
    if (h >= RAM_SIZE) return true;
    uint32_t sz = mem_.getHandleSize(h);
    uint32_t p = mem_.derefHandle(h);
    if (p && sz && sz <= 0x01000000u && p + sz <= RAM_SIZE) {
        out.data.resize(sz);
        mem_.readBytes(p, out.data.data(), sz);
    }
    return true;
}

uint32_t Toolbox::makeAEDescHandleFromItem(const AEDescItem& item) {
    if (item.childHandle) return cloneAEDescHandle(item.childHandle);
    AEDescStore s;
    s.descType = item.descType;
    s.rawData = item.data;
    return createAEDescHandle(s);
}

int16_t Toolbox::dispatchAppleEventDesc(uint32_t aeDescPtr, uint32_t replyDescPtr, uint32_t evClass, uint32_t evID) {
    // Handler lookup: exact match, then class wildcard, id wildcard, double wildcard (app before system)
    const uint32_t kWild = fourCC("****");
    uint32_t proc = 0, refCon = 0;
    int bestScore = -1;
    for (const auto& h : aeHandlers_) {
        bool cm = (h.eventClass == evClass);
        bool cw = (h.eventClass == kWild);
        bool im = (h.eventID == evID);
        bool iw = (h.eventID == kWild);
        if ((cm || cw) && (im || iw)) {
            int score = (cm ? 4 : 0) + (im ? 2 : 0) + (!h.isSysHandler ? 1 : 0);
            if (score > bestScore) { bestScore = score; proc = h.procAddr; refCon = h.refCon; }
        }
    }
    if (bestScore < 0 || proc < 0x000400u || proc >= RAM_SIZE) return -1708; // errAEEventNotHandled
    uint32_t prevType = aeCurrentEventType_;
    uint32_t prevH = aeCurrentEventHandle_;
    if (aeDescPtr && aeDescPtr + 8u <= RAM_SIZE) {
        aeCurrentEventType_ = mem_.read32(aeDescPtr);
        aeCurrentEventHandle_ = mem_.read32(aeDescPtr + 4) & 0x00FFFFFFu;
    }
    aeDispatchCount_++;
    int16_t err = invokeAEHandlerProc(proc, aeDescPtr, replyDescPtr, refCon);
    aeCurrentEventType_ = prevType;
    aeCurrentEventHandle_ = prevH;
    return err;
}

bool Toolbox::coerceAEData(uint32_t fromType, const std::vector<uint8_t>& in,
                           uint32_t toType, std::vector<uint8_t>& out) {
    // Built-in AppleEvent Manager coercions: 'shor' <-> 'long' <-> 'magn' <-> 'comp' <-> 'sing' <-> 'doub'
    // <-> 'TEXT', 'bool' <-> 'shor'/'long'/'TEXT'/'enum'('true'/'fals'), 'enum'/'type'/'keyw'/'prop' <-> 'TEXT'.
    out.clear();
    if (toType == fromType || toType == fourCC("****")) { out = in; return true; }
    enum class K { None, Int, Real, Bool, Text, Code };
    K kind = K::None;
    int64_t iv = 0;
    double rv = 0.0;
    std::string text;
    uint32_t code = 0;
    auto rd = [&](size_t n) -> uint64_t {
        uint64_t v = 0;
        for (size_t i = 0; i < n; ++i) v = (v << 8) | in[i];
        return v;
    };
    if (fromType == fourCC("shor") && in.size() >= 2) { kind = K::Int; iv = static_cast<int16_t>(rd(2)); }
    else if (fromType == fourCC("long") && in.size() >= 4) { kind = K::Int; iv = static_cast<int32_t>(rd(4)); }
    else if (fromType == fourCC("magn") && in.size() >= 4) { kind = K::Int; iv = static_cast<int64_t>(rd(4)); }
    else if (fromType == fourCC("comp") && in.size() >= 8) { kind = K::Int; iv = static_cast<int64_t>(rd(8)); }
    else if (fromType == fourCC("bool") && !in.empty()) { kind = K::Bool; iv = in[0] ? 1 : 0; }
    else if (fromType == fourCC("true")) { kind = K::Bool; iv = 1; }
    else if (fromType == fourCC("fals")) { kind = K::Bool; iv = 0; }
    else if (fromType == fourCC("sing") && in.size() >= 4) {
        uint32_t b = static_cast<uint32_t>(rd(4)); float f; std::memcpy(&f, &b, 4); kind = K::Real; rv = f;
    } else if (fromType == fourCC("doub") && in.size() >= 8) {
        uint64_t b = rd(8); double d; std::memcpy(&d, &b, 8); kind = K::Real; rv = d;
    } else if (fromType == fourCC("TEXT")) {
        kind = K::Text; text.assign(in.begin(), in.end());
    } else if ((fromType == fourCC("enum") || fromType == fourCC("type") || fromType == fourCC("keyw") ||
                fromType == fourCC("prop")) && in.size() >= 4) {
        kind = K::Code; code = static_cast<uint32_t>(rd(4));
        if (code == fourCC("true") || code == fourCC("fals")) { iv = (code == fourCC("true")) ? 1 : 0; }
    }
    if (kind == K::None) return false;

    auto trim = [](std::string s) {
        size_t a = s.find_first_not_of(" \t\r\n");
        size_t b = s.find_last_not_of(" \t\r\n");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    auto lower = [](std::string s) { for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; };
    // Numeric view of the source value
    auto asNumber = [&](double& n, bool& integral) -> bool {
        if (kind == K::Int) { n = static_cast<double>(iv); integral = true; return true; }
        if (kind == K::Real) { n = rv; integral = (std::floor(rv) == rv); return std::isfinite(rv); }
        if (kind == K::Bool) { n = static_cast<double>(iv); integral = true; return true; }
        if (kind == K::Text) {
            std::string t = trim(text);
            if (t.empty()) return false;
            char* end = nullptr;
            n = std::strtod(t.c_str(), &end);
            if (!end || *end != '\0' || !std::isfinite(n)) return false;
            integral = (std::floor(n) == n);
            return true;
        }
        return false;
    };
    auto putBE = [&](uint64_t v, size_t n) {
        out.resize(n);
        for (size_t i = 0; i < n; ++i) out[n - 1 - i] = static_cast<uint8_t>(v >> (8 * i));
    };

    if (toType == fourCC("TEXT")) {
        std::string s;
        if (kind == K::Int) s = std::to_string(iv);
        else if (kind == K::Bool) s = iv ? "true" : "false";
        else if (kind == K::Real) { char buf[48]; std::snprintf(buf, sizeof(buf), "%.15g", rv); s = buf; }
        else if (kind == K::Code) { for (int i = 3; i >= 0; --i) s.push_back(static_cast<char>((code >> (8 * i)) & 0xFF)); }
        else return false;
        out.assign(s.begin(), s.end());
        return true;
    }
    if (toType == fourCC("bool")) {
        if (kind == K::Text) {
            std::string t = lower(trim(text));
            if (t == "true" || t == "1") iv = 1;
            else if (t == "false" || t == "0") iv = 0;
            else return false;
        } else if (kind == K::Code) {
            if (code != fourCC("true") && code != fourCC("fals")) return false;
        } else if (kind == K::Int) {
            if (iv != 0 && iv != 1) return false;
        } else if (kind != K::Bool) {
            return false;
        }
        out = {static_cast<uint8_t>(iv ? 1 : 0)};
        return true;
    }
    if (toType == fourCC("enum") || toType == fourCC("type") || toType == fourCC("keyw") || toType == fourCC("prop")) {
        if (kind == K::Code) { putBE(code, 4); return true; }
        if (kind == K::Bool && toType == fourCC("enum")) { putBE(iv ? fourCC("true") : fourCC("fals"), 4); return true; }
        if (kind == K::Text && text.size() == 4) { out.assign(text.begin(), text.end()); return true; }
        return false;
    }
    double n = 0.0;
    bool integral = false;
    if (toType == fourCC("shor") || toType == fourCC("long") || toType == fourCC("magn") || toType == fourCC("comp")) {
        if (kind == K::Code || !asNumber(n, integral)) return false;
        double r = std::nearbyint(n);
        if (toType == fourCC("shor")) { if (r < -32768.0 || r > 32767.0) return false; putBE(static_cast<uint16_t>(static_cast<int16_t>(r)), 2); }
        else if (toType == fourCC("long")) { if (r < -2147483648.0 || r > 2147483647.0) return false; putBE(static_cast<uint32_t>(static_cast<int32_t>(r)), 4); }
        else if (toType == fourCC("magn")) { if (r < 0.0 || r > 4294967295.0) return false; putBE(static_cast<uint32_t>(r), 4); }
        else { if (std::fabs(r) > 9.2e18) return false; putBE(static_cast<uint64_t>(static_cast<int64_t>(r)), 8); }
        return true;
    }
    if (toType == fourCC("sing") || toType == fourCC("doub")) {
        if (kind == K::Code || kind == K::Bool || !asNumber(n, integral)) return false;
        if (toType == fourCC("sing")) { float f = static_cast<float>(n); uint32_t b; std::memcpy(&b, &f, 4); putBE(b, 4); }
        else { uint64_t b; std::memcpy(&b, &n, 8); putBE(b, 8); }
        return true;
    }
    return false;
}

void Toolbox::postAppleEvent(
    uint32_t eventClass, uint32_t eventID,
    const std::vector<std::pair<uint32_t, std::pair<uint32_t, std::vector<uint8_t>>>>& params) {
    QueuedAppleEvent qev;
    qev.eventClass = eventClass;
    qev.eventID = eventID;
    for (const auto& kv : params) {
        AEDescItem item;
        item.keyword = kv.first;
        item.descType = kv.second.first;
        item.data = kv.second.second;
        qev.params.push_back(std::move(item));
    }
    pendingAEEvents_.push_back(std::move(qev));

    MacEvent ev;
    ev.what = kHighLevelEvent;
    ev.message = eventClass;
    ev.when = ticks_;
    ev.where = {
        static_cast<int16_t>((eventID >> 16) & 0xFFFFu),
        static_cast<int16_t>(eventID & 0xFFFFu)
    };
    ev.modifiers = curModifiers_;
    events_.push_back(ev);
}

void Toolbox::postOpenDocumentsAppleEvent(const std::vector<std::string>& docNames) {
    AEDescStore listStore;
    listStore.descType = fourCC("list");
    listStore.isList = true;
    for (const auto& name : docNames) {
        // Build classic 70-byte FSSpec: vRefNum(2), parID(4), Str63 name(64)
        std::vector<uint8_t> fss(70, 0);
        uint16_t vref = static_cast<uint16_t>(MacVFS::DEFAULT_VREFNUM);
        uint32_t par  = static_cast<uint32_t>(vfs_.appDirID());
        fss[0] = static_cast<uint8_t>(vref >> 8);
        fss[1] = static_cast<uint8_t>(vref & 0xFF);
        fss[2] = static_cast<uint8_t>((par >> 24) & 0xFF);
        fss[3] = static_cast<uint8_t>((par >> 16) & 0xFF);
        fss[4] = static_cast<uint8_t>((par >> 8) & 0xFF);
        fss[5] = static_cast<uint8_t>(par & 0xFF);
        size_t nlen = std::min<size_t>(name.size(), 63u);
        fss[6] = static_cast<uint8_t>(nlen);
        std::memcpy(fss.data() + 7, name.data(), nlen);
        AEDescItem entry;
        entry.descType = fourCC("fss ");
        entry.data = std::move(fss);
        listStore.items.push_back(std::move(entry));
    }
    uint32_t listH = createAEDescHandle(listStore);

    QueuedAppleEvent qev;
    qev.eventClass = fourCC("aevt");
    qev.eventID = fourCC("odoc");
    AEDescItem dirObj;
    dirObj.keyword = fourCC("----"); // keyDirectObject
    dirObj.descType = fourCC("list");
    dirObj.childHandle = listH;
    qev.params.push_back(std::move(dirObj));
    pendingAEEvents_.push_back(std::move(qev));

    MacEvent ev;
    ev.what = kHighLevelEvent;
    ev.message = fourCC("aevt");
    ev.when = ticks_;
    ev.where = {
        static_cast<int16_t>((fourCC("odoc") >> 16) & 0xFFFFu),
        static_cast<int16_t>(fourCC("odoc") & 0xFFFFu)
    };
    ev.modifiers = curModifiers_;
    events_.push_back(ev);
}

bool Toolbox::requestQuitViaAppleEvent() {
    uint32_t kAevt = fourCC("aevt");
    uint32_t kQuit = fourCC("quit");
    uint32_t kWild = fourCC("****");
    bool hasQuitHandler = false;
    for (const auto& h : aeHandlers_) {
        if ((h.eventClass == kAevt || h.eventClass == kWild) &&
            (h.eventID == kQuit || h.eventID == kWild)) {
            hasQuitHandler = true;
            break;
        }
    }
    if (!hasQuitHandler) return false;
    postAppleEvent(kAevt, kQuit);
    return true;
}

int16_t Toolbox::invokeAEHandlerProc(uint32_t procAddr, uint32_t aePtr, uint32_t replyPtr, uint32_t refCon) {
    procAddr &= 0x00FFFFFFu;
    if (!procAddr || !aeFinishTramp_ || aeDepth_ >= 4 || cpu_.halted) return -1708;

    uint32_t savedD[8], savedA[8];
    for (int i = 0; i < 8; ++i) { savedD[i] = cpu_.d[i]; savedA[i] = cpu_.a[i]; }
    uint32_t savedPC = cpu_.pc;
    uint16_t savedSR = cpu_.sr;
    bool savedYield = cpu_.yieldRequested;
    bool savedIdle  = idleYieldFrame_;
    uint32_t savedTrampRet = trampolineReturnPC_;

    // Pascal ABI: FUNCTION MyAEHandler(theAE: AppleEvent*; reply: AppleEvent*; refCon: LongInt): OSErr;
    cpu_.push16(0);               // OSErr result slot
    cpu_.push32(aePtr);           // theAppleEvent
    cpu_.push32(replyPtr);        // reply
    cpu_.push32(refCon);          // handlerRefcon
    cpu_.push32(aeFinishTramp_);  // return -> 0xAE76

    cpu_.pc = procAddr;
    cpu_.yieldRequested = false;
    aeDepth_++;
    bool prevReturned = aeReturned_;
    aeReturned_ = false;

    int budget = 500000;
    while (!aeReturned_ && !cpu_.halted && budget > 0) {
        int ran = cpu_.run(std::min(budget, 8192));
        budget -= ran;
        if (ran == 0) break;
    }

    int16_t err = aeReturned_ ? static_cast<int16_t>(cpu_.pop16()) : -1708;
    aeReturned_ = prevReturned;
    aeDepth_--;

    for (int i = 0; i < 8; ++i) { cpu_.d[i] = savedD[i]; cpu_.a[i] = savedA[i]; }
    cpu_.pc = savedPC;
    cpu_.sr = savedSR;
    cpu_.yieldRequested = savedYield;
    idleYieldFrame_ = savedIdle;
    trampolineReturnPC_ = savedTrampRet;
    return err;
}

// --- Notification Manager helpers ---
void Toolbox::invokeNMResponseProc(uint32_t procAddr, uint32_t nmRecPtr) {
    procAddr &= 0x00FFFFFFu;
    if (!procAddr || !nmFinishTramp_ || nmDepth_ > 0 || cpu_.halted) return;

    uint32_t savedD[8], savedA[8];
    for (int i = 0; i < 8; ++i) { savedD[i] = cpu_.d[i]; savedA[i] = cpu_.a[i]; }
    uint32_t savedPC = cpu_.pc;
    uint16_t savedSR = cpu_.sr;
    bool savedYield = cpu_.yieldRequested;
    bool savedIdle  = idleYieldFrame_;
    uint32_t savedTrampRet = trampolineReturnPC_;

    // Pascal ABI: PROCEDURE MyResponse(nmReqPtr: NMRecPtr);
    cpu_.push32(nmRecPtr & 0x00FFFFFFu);
    cpu_.push32(nmFinishTramp_); // return -> 0xAE75

    cpu_.pc = procAddr;
    cpu_.yieldRequested = false;
    nmDepth_++;
    nmReturned_ = false;

    int budget = 250000;
    while (!nmReturned_ && !cpu_.halted && budget > 0) {
        int ran = cpu_.run(std::min(budget, 8192));
        budget -= ran;
        if (ran == 0) break;
    }

    nmDepth_--;
    for (int i = 0; i < 8; ++i) { cpu_.d[i] = savedD[i]; cpu_.a[i] = savedA[i]; }
    cpu_.pc = savedPC;
    cpu_.sr = savedSR;
    cpu_.yieldRequested = savedYield;
    idleYieldFrame_ = savedIdle;
    trampolineReturnPC_ = savedTrampRet;
}

void Toolbox::pumpNotifications() {
    if (nmQueue_.empty() || nmDepth_ > 0 || cpu_.halted) return;
    std::vector<std::pair<uint32_t, uint32_t>> toInvoke;
    std::vector<uint32_t> toAutoRemove;
    for (auto& e : nmQueue_) {
        if (e.fired) continue;
        e.fired = true;
        if (e.respProc == 0xFFFFFFFFu) {
            toAutoRemove.push_back(e.recPtr);
        } else if ((e.respProc & 0x00FFFFFFu) >= 0x000400u && (e.respProc & 0x00FFFFFFu) < RAM_SIZE) {
            toInvoke.push_back({e.respProc, e.recPtr});
        }
    }
    for (uint32_t p : toAutoRemove) {
        nmQueue_.erase(std::remove_if(nmQueue_.begin(), nmQueue_.end(),
                                      [p](const NMQueueEntry& e) { return e.recPtr == p; }),
                       nmQueue_.end());
    }
    for (const auto& [proc, rec] : toInvoke) {
        if (cpu_.halted || !appRunning_) break;
        invokeNMResponseProc(proc, rec);
    }
}

// --- Color Picker (_Pack12 0xA82E & GetColor 0xAA80) ---
namespace {
constexpr RGBColor kClassicColorSwatches[16] = {
    {255, 255, 255}, {252, 243, 5},   {255, 100, 3},   {221, 9, 7},
    {242, 8, 132},   {71, 0, 165},    {0, 0, 211},     {2, 171, 234},
    {31, 183, 20},   {0, 100, 18},    {86, 44, 5},     {144, 113, 58},
    {192, 192, 192}, {128, 128, 128}, {64, 64, 64},    {0, 0, 0},
};
} // namespace

void Toolbox::drawColorPickerDialog() {
    PortSurface savedSurf = qd_.targetSurface();
    qd_.clearTargetSurface();
    GrafState saved = qd_.state();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    qd_.penNormal();
    qd_.setForeColor({0, 0, 0});
    qd_.setBackColor({255, 255, 255});

    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    int dw = 288, dh = 196;
    int dl = std::max(16, (sw - dw) / 2);
    int dt = std::max(28, (sh - dh) / 2);
    MacRect dlg = {static_cast<int16_t>(dt), static_cast<int16_t>(dl),
                   static_cast<int16_t>(dt + dh), static_cast<int16_t>(dl + dw)};

    qd_.fillRect({static_cast<int16_t>(dlg.top + 3), dlg.right,
                  static_cast<int16_t>(dlg.bottom + 3), static_cast<int16_t>(dlg.right + 3)}, QuickDraw::PAT_BLACK);
    qd_.fillRect({dlg.bottom, static_cast<int16_t>(dlg.left + 3),
                  static_cast<int16_t>(dlg.bottom + 3), static_cast<int16_t>(dlg.right + 3)}, QuickDraw::PAT_BLACK);
    qd_.fillRect(dlg, QuickDraw::PAT_WHITE);
    qd_.frameRect(dlg);
    qd_.frameRect({static_cast<int16_t>(dlg.top + 3), static_cast<int16_t>(dlg.left + 3),
                   static_cast<int16_t>(dlg.bottom - 3), static_cast<int16_t>(dlg.right - 3)});

    qd_.state().txFont = FONT_CHICAGO;
    std::string title = colorPicker_.prompt.empty() ? "Pick a color:" : colorPicker_.prompt;
    qd_.drawStringAt(static_cast<int16_t>(dl + 14), static_cast<int16_t>(dt + 24), title);

    // 4x4 classic Mac color swatch grid
    for (int i = 0; i < 16; ++i) {
        int col = i % 4;
        int row = i / 4;
        MacRect sr = {static_cast<int16_t>(dt + 36 + row * 28), static_cast<int16_t>(dl + 16 + col * 36),
                      static_cast<int16_t>(dt + 36 + row * 28 + 22), static_cast<int16_t>(dl + 16 + col * 36 + 30)};
        if (qd_.colorMode()) qd_.fillRectRGB(sr, kClassicColorSwatches[i]);
        else qd_.fillRect(sr, (i == 15) ? QuickDraw::PAT_BLACK : ((i == 0) ? QuickDraw::PAT_WHITE : QuickDraw::PAT_GRAY));
        qd_.frameRect(sr);
        if (colorPicker_.selectedSwatch == i) {
            qd_.frameRect({static_cast<int16_t>(sr.top - 2), static_cast<int16_t>(sr.left - 2),
                           static_cast<int16_t>(sr.bottom + 2), static_cast<int16_t>(sr.right + 2)});
        }
    }

    // Current vs Original swatch preview
    MacRect newR = {static_cast<int16_t>(dt + 36), static_cast<int16_t>(dl + 176),
                    static_cast<int16_t>(dt + 72), static_cast<int16_t>(dl + 268)};
    MacRect oldR = {static_cast<int16_t>(dt + 72), static_cast<int16_t>(dl + 176),
                    static_cast<int16_t>(dt + 108), static_cast<int16_t>(dl + 268)};
    if (qd_.colorMode()) {
        qd_.fillRectRGB(newR, {static_cast<uint8_t>(colorPicker_.curColor.r >> 8),
                               static_cast<uint8_t>(colorPicker_.curColor.g >> 8),
                               static_cast<uint8_t>(colorPicker_.curColor.b >> 8)});
        qd_.fillRectRGB(oldR, {static_cast<uint8_t>(colorPicker_.inColor.r >> 8),
                               static_cast<uint8_t>(colorPicker_.inColor.g >> 8),
                               static_cast<uint8_t>(colorPicker_.inColor.b >> 8)});
    }
    qd_.frameRect(newR);
    qd_.frameRect(oldR);

    MacRect cancelBtn = {static_cast<int16_t>(dt + 158), static_cast<int16_t>(dl + 124),
                         static_cast<int16_t>(dt + 180), static_cast<int16_t>(dl + 194)};
    MacRect okBtn     = {static_cast<int16_t>(dt + 158), static_cast<int16_t>(dl + 206),
                         static_cast<int16_t>(dt + 180), static_cast<int16_t>(dl + 272)};
    qd_.frameRoundRect(cancelBtn, 8, 8);
    qd_.drawCenteredString(cancelBtn, "Cancel");
    qd_.frameRoundRect(okBtn, 8, 8);
    qd_.frameRoundRect({static_cast<int16_t>(okBtn.top - 3), static_cast<int16_t>(okBtn.left - 3),
                        static_cast<int16_t>(okBtn.bottom + 3), static_cast<int16_t>(okBtn.right + 3)}, 10, 10);
    qd_.drawCenteredString(okBtn, "OK");

    qd_.state() = saved;
    qd_.setTargetSurface(savedSurf);
    mem_.markDisplayDirty();
}

bool Toolbox::handleGetColorCommon(bool viaPack12) {
    // Stack layout:
    //   viaPack12=true:  [sel(2) at +0] [outColor*(4) at +2] [inColor*(4) at +6] [prompt*(4) at +10] [where(4) at +14] [Boolean result(2) at +18]
    //   viaPack12=false: [outColor*(4) at +0] [inColor*(4) at +4] [prompt*(4) at +8] [where(4) at +12] [Boolean result(2) at +16]
    uint32_t off = viaPack12 ? 2u : 0u;
    if (!colorPicker_.active) {
        uint32_t outPtr    = mem_.read32(cpu_.a[7] + off + 0u) & 0x00FFFFFFu;
        uint32_t inPtr     = mem_.read32(cpu_.a[7] + off + 4u) & 0x00FFFFFFu;
        uint32_t promptPtr = mem_.read32(cpu_.a[7] + off + 8u) & 0x00FFFFFFu;
        MacRGB16 inCol{0, 0, 0};
        if (inPtr && inPtr + 6u <= RAM_SIZE) {
            inCol = {mem_.read16(inPtr + 0), mem_.read16(inPtr + 2), mem_.read16(inPtr + 4)};
        }

        auto finishGetColor = [&](bool ok, MacRGB16 chosen) {
            if (ok && outPtr && outPtr + 6u <= RAM_SIZE) {
                mem_.write16(outPtr + 0, chosen.r);
                mem_.write16(outPtr + 2, chosen.g);
                mem_.write16(outPtr + 4, chosen.b);
            }
            if (viaPack12) cpu_.pop16();
            cpu_.pop32(); cpu_.pop32(); cpu_.pop32(); cpu_.pop32();
            mem_.write16(cpu_.a[7], ok ? 0x0100 : 0x0000);
        };

        if (cpOverrideEnabled_) {
            finishGetColor(cpOverrideAccept_, cpOverrideColor_);
            return true;
        }
        if (!isInteractiveModal()) {
            finishGetColor(true, inCol);
            return true;
        }

        colorPicker_ = {};
        colorPicker_.active = true;
        colorPicker_.viaPack12 = viaPack12;
        colorPicker_.outColorPtr = outPtr;
        colorPicker_.inColor = inCol;
        colorPicker_.curColor = inCol;
        colorPicker_.prompt = promptPtr ? mem_.readPString(promptPtr) : "Pick a color:";
        colorPicker_.selectedSwatch = -1;
        colorPicker_.needsRedraw = true;
    }

    int sw = static_cast<int>(mem_.screenWidth());
    int sh = static_cast<int>(mem_.screenHeight());
    int dw = 288, dh = 196;
    int dl = std::max(16, (sw - dw) / 2);
    int dt = std::max(28, (sh - dh) / 2);
    MacRect cancelBtn = {static_cast<int16_t>(dt + 158), static_cast<int16_t>(dl + 124),
                         static_cast<int16_t>(dt + 180), static_cast<int16_t>(dl + 194)};
    MacRect okBtn     = {static_cast<int16_t>(dt + 158), static_cast<int16_t>(dl + 206),
                         static_cast<int16_t>(dt + 180), static_cast<int16_t>(dl + 272)};

    bool decided = false;
    bool accepted = false;
    while (!events_.empty() && !decided) {
        MacEvent ev = events_.front();
        events_.pop_front();
        if (ev.what == keyDown || ev.what == autoKey) {
            uint8_t ch = static_cast<uint8_t>(ev.message & 0xFFu);
            if (ch == 13 || ch == 3) { decided = true; accepted = true; }
            else if (ch == 27 || ((ev.modifiers & 0x0100u) && ch == '.')) { decided = true; accepted = false; }
        } else if (ev.what == MacEventWhat::mouseDown) {
            int mx = ev.where.h, my = ev.where.v;
            if (okBtn.contains(mx, my)) { decided = true; accepted = true; }
            else if (cancelBtn.contains(mx, my)) { decided = true; accepted = false; }
            else {
                for (int i = 0; i < 16; ++i) {
                    int col = i % 4, row = i / 4;
                    MacRect sr = {static_cast<int16_t>(dt + 36 + row * 28), static_cast<int16_t>(dl + 16 + col * 36),
                                  static_cast<int16_t>(dt + 36 + row * 28 + 22), static_cast<int16_t>(dl + 16 + col * 36 + 30)};
                    if (sr.contains(mx, my)) {
                        colorPicker_.selectedSwatch = i;
                        colorPicker_.curColor = {
                            static_cast<uint16_t>(kClassicColorSwatches[i].r * 257u),
                            static_cast<uint16_t>(kClassicColorSwatches[i].g * 257u),
                            static_cast<uint16_t>(kClassicColorSwatches[i].b * 257u)
                        };
                        colorPicker_.needsRedraw = true;
                        break;
                    }
                }
            }
        }
    }

    if (!decided) {
        if (colorPicker_.needsRedraw) {
            drawColorPickerDialog();
            colorPicker_.needsRedraw = false;
        }
        cpu_.pc = (cpu_.pc - 2) & 0x00FFFFFFu;
        idleYieldFrame_ = true;
        cpu_.requestYield();
        return true;
    }

    if (accepted && colorPicker_.outColorPtr && colorPicker_.outColorPtr + 6u <= RAM_SIZE) {
        mem_.write16(colorPicker_.outColorPtr + 0, colorPicker_.curColor.r);
        mem_.write16(colorPicker_.outColorPtr + 2, colorPicker_.curColor.g);
        mem_.write16(colorPicker_.outColorPtr + 4, colorPicker_.curColor.b);
    }
    bool pack12 = colorPicker_.viaPack12;
    colorPicker_.active = false;
    if (pack12) cpu_.pop16();
    cpu_.pop32(); cpu_.pop32(); cpu_.pop32(); cpu_.pop32();
    mem_.write16(cpu_.a[7], accepted ? 0x0100 : 0x0000);
    redrawDesktopAndWindows();
    return true;
}

bool Toolbox::handlePack12ColorPicker() {
    // Peek selector first (for cooperative re-execution of GetColor!)
    int16_t sel = static_cast<int16_t>(mem_.read16(cpu_.a[7]));
    if (sel == 9) {
        return handleGetColorCommon(true);
    }
    cpu_.pop16(); // consume selector
    auto toUnit = [](uint16_t v) -> double { return static_cast<double>(v) / 65535.0; };
    auto fromUnit = [](double v) -> uint16_t {
        return static_cast<uint16_t>(std::lround(std::clamp(v, 0.0, 1.0) * 65535.0));
    };
    switch (sel) {
        case 1: { // Fix2SmallFract(f: Fixed) -> SmallFract(2)
            uint32_t f = cpu_.pop32();
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(f & 0xFFFFu));
            return true;
        }
        case 2: { // SmallFract2Fix(s: SmallFract) -> Fixed(4)
            uint16_t s = cpu_.pop16();
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(s));
            return true;
        }
        case 3: { // CMY2RGB(cColor*, rColor*)
            uint32_t rPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t cPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (cPtr && rPtr) {
                mem_.write16(rPtr + 0, static_cast<uint16_t>(65535u - mem_.read16(cPtr + 0)));
                mem_.write16(rPtr + 2, static_cast<uint16_t>(65535u - mem_.read16(cPtr + 2)));
                mem_.write16(rPtr + 4, static_cast<uint16_t>(65535u - mem_.read16(cPtr + 4)));
            }
            return true;
        }
        case 4: { // RGB2CMY(rColor*, cColor*)
            uint32_t cPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t rPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (cPtr && rPtr) {
                mem_.write16(cPtr + 0, static_cast<uint16_t>(65535u - mem_.read16(rPtr + 0)));
                mem_.write16(cPtr + 2, static_cast<uint16_t>(65535u - mem_.read16(rPtr + 2)));
                mem_.write16(cPtr + 4, static_cast<uint16_t>(65535u - mem_.read16(rPtr + 4)));
            }
            return true;
        }
        case 7: { // HSV2RGB(hColor*, rColor*)
            uint32_t rPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t hPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (hPtr && rPtr) {
                double h = toUnit(mem_.read16(hPtr + 0)) * 6.0;
                double s = toUnit(mem_.read16(hPtr + 2));
                double v = toUnit(mem_.read16(hPtr + 4));
                int hi = static_cast<int>(std::floor(h)) % 6;
                double f = h - std::floor(h);
                double p = v * (1.0 - s);
                double q = v * (1.0 - f * s);
                double t = v * (1.0 - (1.0 - f) * s);
                double rr = v, gg = t, bb = p;
                if (hi == 1) { rr = q; gg = v; bb = p; }
                else if (hi == 2) { rr = p; gg = v; bb = t; }
                else if (hi == 3) { rr = p; gg = q; bb = v; }
                else if (hi == 4) { rr = t; gg = p; bb = v; }
                else if (hi == 5) { rr = v; gg = p; bb = q; }
                mem_.write16(rPtr + 0, fromUnit(rr));
                mem_.write16(rPtr + 2, fromUnit(gg));
                mem_.write16(rPtr + 4, fromUnit(bb));
            }
            return true;
        }
        case 8: { // RGB2HSV(rColor*, hColor*)
            uint32_t hPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t rPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (hPtr && rPtr) {
                double r = toUnit(mem_.read16(rPtr + 0));
                double g = toUnit(mem_.read16(rPtr + 2));
                double b = toUnit(mem_.read16(rPtr + 4));
                double mx = std::max({r, g, b});
                double mn = std::min({r, g, b});
                double d = mx - mn;
                double h = 0.0;
                if (d > 1e-9) {
                    if (mx == r) h = std::fmod((g - b) / d + 6.0, 6.0) / 6.0;
                    else if (mx == g) h = ((b - r) / d + 2.0) / 6.0;
                    else h = ((r - g) / d + 4.0) / 6.0;
                }
                double s = (mx > 1e-9) ? (d / mx) : 0.0;
                mem_.write16(hPtr + 0, fromUnit(h));
                mem_.write16(hPtr + 2, fromUnit(s));
                mem_.write16(hPtr + 4, fromUnit(mx));
            }
            return true;
        }
        case 5: { // HSL2RGB(hColor*, rColor*)
            uint32_t rPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t hPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (hPtr && rPtr) {
                double h = toUnit(mem_.read16(hPtr + 0));
                double s = toUnit(mem_.read16(hPtr + 2));
                double l = toUnit(mem_.read16(hPtr + 4));
                auto hue2rgb = [](double p, double q, double t) {
                    if (t < 0.0) t += 1.0;
                    if (t > 1.0) t -= 1.0;
                    if (t < 1.0 / 6.0) return p + (q - p) * 6.0 * t;
                    if (t < 0.5) return q;
                    if (t < 2.0 / 3.0) return p + (q - p) * (2.0 / 3.0 - t) * 6.0;
                    return p;
                };
                double rr = l, gg = l, bb = l;
                if (s > 1e-9) {
                    double q = (l < 0.5) ? (l * (1.0 + s)) : (l + s - l * s);
                    double p = 2.0 * l - q;
                    rr = hue2rgb(p, q, h + 1.0 / 3.0);
                    gg = hue2rgb(p, q, h);
                    bb = hue2rgb(p, q, h - 1.0 / 3.0);
                }
                mem_.write16(rPtr + 0, fromUnit(rr));
                mem_.write16(rPtr + 2, fromUnit(gg));
                mem_.write16(rPtr + 4, fromUnit(bb));
            }
            return true;
        }
        case 6: { // RGB2HSL(rColor*, hColor*)
            uint32_t hPtr = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t rPtr = cpu_.pop32() & 0x00FFFFFFu;
            if (hPtr && rPtr) {
                double r = toUnit(mem_.read16(rPtr + 0));
                double g = toUnit(mem_.read16(rPtr + 2));
                double b = toUnit(mem_.read16(rPtr + 4));
                double mx = std::max({r, g, b});
                double mn = std::min({r, g, b});
                double l = (mx + mn) * 0.5;
                double d = mx - mn;
                double h = 0.0, s = 0.0;
                if (d > 1e-9) {
                    s = (l > 0.5) ? (d / (2.0 - mx - mn)) : (d / (mx + mn));
                    if (mx == r) h = std::fmod((g - b) / d + 6.0, 6.0) / 6.0;
                    else if (mx == g) h = ((b - r) / d + 2.0) / 6.0;
                    else h = ((r - g) / d + 4.0) / 6.0;
                }
                mem_.write16(hPtr + 0, fromUnit(h));
                mem_.write16(hPtr + 2, fromUnit(s));
                mem_.write16(hPtr + 4, fromUnit(l));
            }
            return true;
        }
        default:
            return false;
    }
}

} // namespace mac
