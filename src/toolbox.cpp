#include "toolbox.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>

namespace mac {

Toolbox::Toolbox(Memory& mem, M68kCPU& cpu, QuickDraw& qd)
    : mem_(mem), cpu_(cpu), qd_(qd), web_(qd) {
    cpu_.setTrapHandler([this](uint16_t op, M68kCPU&) {
        handleTrap(op);
    });
    reset();
}

void Toolbox::reset() {
    appRunning_ = false;
    appCrashed_ = false;
    crashDialogDrawn_ = false;
    appHasHiResHeader_ = false;
    savedDesktopHiRes_ = false;
    resolutionFallbackActive_ = false;
    consecutiveNullEvents_ = 0;
    idleYieldFrame_ = false;
    appName_.clear();
    appResources_.clear();
    windows_.clear();
    menus_.clear();
    controls_.clear();
    dialogs_.clear();
    for (auto& s : paramText_) s.clear();
    loadedSegments_.clear();
    events_.clear();
    trapLog_.clear();
    qdGlobalsPtr_ = 0;
    currentPort_ = 0;
    screenPort_ = 0;
    mainGDeviceHandle_ = 0;
    mainPixMapHandle_ = 0;
    resLoadEnabled_ = true;
    hilitedMenuID_ = 0;
    openMenuIdx_ = -1;
    ticks_ = 0;
    beepPending_ = false;
    scrapInfoPtr_ = 0;
}

void Toolbox::stopApplication() {
    bool restoreHiRes = resolutionFallbackActive_;
    bool targetHiRes = savedDesktopHiRes_;
    appRunning_ = false;
    appCrashed_ = false;
    crashDialogDrawn_ = false;
    appHasHiResHeader_ = false;
    resolutionFallbackActive_ = false;
    cpu_.halted = true;
    windows_.clear();
    menus_.clear();
    controls_.clear();
    dialogs_.clear();
    for (auto& s : paramText_) s.clear();
    loadedSegments_.clear();
    events_.clear();
    appName_.clear();
    mainGDeviceHandle_ = 0;
    mainPixMapHandle_ = 0;
    scrapInfoPtr_ = 0;
    if (restoreHiRes) {
        qd_.setHiResMode(targetHiRes);
    }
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
            case 0xA00C: return "_GetFileInfo";
            case 0xA00D: return "_SetFileInfo";
            case 0xA00E: return "_UnmountVol";
            case 0xA00F: return "_MountVol";
            case 0xA011: return "_GetEOF";
            case 0xA012: return "_SetEOF";
            case 0xA013: return "_Allocate";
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
            case 0xA051: return "_ReadXPRam";
            case 0xA052: return "_WriteXPRam";
            case 0xA054: return "_UprString";
            case 0xA055: return "_StripAddress";
            case 0xA05D: return "_SwapMMUMode";
            case 0xA060: return "_HFSDispatch";
            case 0xA062: return "_PurgeSpace";
            case 0xA063: return "_MaxApplZone";
            case 0xA064: return "_MoveHHi";
            case 0xA065: return "_StackSpace";
            case 0xA066: return "_NewEmptyHandle";
            case 0xA069: return "_HGetState";
            case 0xA06A: return "_HSetState";
            case 0xA06E: return "_SlotManager";
            case 0xA090: return "_SysEnvirons";
            case 0xA092: return "_NSetTrapAddress";
            case 0xA093: return "_NGetTrapAddress";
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
        case 0xA854: return "_ShieldCursor";
        case 0xA856: return "_ObscureCursor";
        case 0xA861: return "_Random";
        case 0xA862: return "_ForeColor";
        case 0xA863: return "_BackColor";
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
        case 0xA8FB: return "_MapRect";
        case 0xA8FC: return "_MapRgn";
        case 0xA8FD: return "_MapPoly";
        case 0xA8EC: return "_CopyBits";
        case 0xA8EF: return "_ScrollRect";
        case 0xA8F3: return "_OpenPicture";
        case 0xA8F4: return "_PicComment";
        case 0xA8F5: return "_ClosePicture";
        case 0xA8F6: return "_DrawPicture";
        case 0xA8F7: return "_KillPicture";
        case 0xAE00: return "_WebNavigate";
        case 0xAE01: return "_WebRender";
        case 0xAE02: return "_WebClick";
        case 0xAE03: return "_WebScroll";
        case 0xAE04: return "_WebGetURL";
        case 0xAE05: return "_WebToggleJS";
        case 0xAE06: return "_WebGetStatus";
        case 0xAE07: return "_WebKey";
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
        case 0xA9E7: return "_MoreMasters";
        case 0xA9EE: return "_Pack7 (NumToString)";
        case 0xA9EF: return "_PtrAndHand";
        case 0xA9F9: return "_InfoScrap";
        case 0xA9FC: return "_ZeroScrap";
        case 0xA9FD: return "_GetScrap";
        case 0xA9FE: return "_PutScrap";
        case 0xA9FF: case 0xABFF: return "_DebugStr";
        case 0xA94A: return "_PlotIcon";
        default:     return "_UnknownTrap";
    }
}

void Toolbox::initGrafPortStruct(uint32_t portPtr, const MacRect& bounds, const MacRect& portRect) {
    mem_.zeroBytes(portPtr, 108);
    // portBits at +2: baseAddr(4), rowBytes(2), bounds(8)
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
    // bkPat (+32) = white, fillPat (+40) = black
    mem_.writeBytes(portPtr + 32, QuickDraw::PAT_WHITE.data(), 8);
    mem_.writeBytes(portPtr + 40, QuickDraw::PAT_BLACK.data(), 8);
    // pnSize (+52) = (1,1), pnMode (+56) = patCopy(8), pnPat (+58) = black
    mem_.write16(portPtr + 52, 1);
    mem_.write16(portPtr + 54, 1);
    mem_.write16(portPtr + 56, patCopy);
    mem_.writeBytes(portPtr + 58, QuickDraw::PAT_BLACK.data(), 8);
    // txFont (+68) = Chicago, txMode (+72) = srcOr, txSize (+74) = 12
    mem_.write16(portPtr + 68, FONT_CHICAGO);
    mem_.write16(portPtr + 72, srcOr);
    mem_.write16(portPtr + 74, 12);
}

void Toolbox::syncQuickDrawFromPort(uint32_t portPtr) {
    if (!portPtr) return;
    MacRect bounds   = mem_.readRect(portPtr + 8);
    MacRect portRect = mem_.readRect(portPtr + 16);
    // Origin: portBits.bounds maps screen (0,0) to local (bounds.left, bounds.top),
    // so local (x,y) maps to global (x - bounds.left, y - bounds.top)!
    qd_.setOrigin(static_cast<int16_t>(-bounds.left), static_cast<int16_t>(-bounds.top));

    // Compute effective clip rect in global coordinates (intersect portRect, visRgn, clipRgn, screen)
    MacRect gPort = {
        static_cast<int16_t>(portRect.top - bounds.top),
        static_cast<int16_t>(portRect.left - bounds.left),
        static_cast<int16_t>(portRect.bottom - bounds.top),
        static_cast<int16_t>(portRect.right - bounds.left)
    };
    MacRect clip = {
        std::max<int16_t>(0, gPort.top),
        std::max<int16_t>(0, gPort.left),
        std::min<int16_t>(static_cast<int16_t>(mem_.screenHeight()), gPort.bottom),
        std::min<int16_t>(static_cast<int16_t>(mem_.screenWidth()), gPort.right)
    };
    uint32_t clipRgnH = mem_.read32(portPtr + 28);
    if (clipRgnH) {
        MacRect cr = regionToRect(clipRgnH);
        MacRect gcr = {
            static_cast<int16_t>(cr.top - bounds.top),
            static_cast<int16_t>(cr.left - bounds.left),
            static_cast<int16_t>(cr.bottom - bounds.top),
            static_cast<int16_t>(cr.right - bounds.left)
        };
        clip.top    = std::max(clip.top, gcr.top);
        clip.left   = std::max(clip.left, gcr.left);
        clip.bottom = std::min(clip.bottom, gcr.bottom);
        clip.right  = std::min(clip.right, gcr.right);
    }
    qd_.setClipRect(clip);

    GrafState& s = qd_.state();
    mem_.readBytes(portPtr + 32, s.backPat.data(), 8);
    s.penLoc = mem_.readPoint(portPtr + 48);
    s.penH = static_cast<int16_t>(mem_.read16(portPtr + 52));
    s.penW = static_cast<int16_t>(mem_.read16(portPtr + 54));
    if (s.penW <= 0) s.penW = 1;
    if (s.penH <= 0) s.penH = 1;
    s.penMode = static_cast<int16_t>(mem_.read16(portPtr + 56));
    mem_.readBytes(portPtr + 58, s.penPat.data(), 8);
    s.pnVis  = static_cast<int16_t>(mem_.read16(portPtr + 66));
    s.txFont = static_cast<int16_t>(mem_.read16(portPtr + 68));
    s.txFace = mem_.read8(portPtr + 70);
    s.txMode = static_cast<int16_t>(mem_.read16(portPtr + 72));
    s.txSize = static_cast<int16_t>(mem_.read16(portPtr + 74));
}

void Toolbox::syncPortFromQuickDraw(uint32_t portPtr) {
    if (!portPtr) return;
    const GrafState& s = qd_.state();
    mem_.writeBytes(portPtr + 32, s.backPat.data(), 8);
    mem_.writePoint(portPtr + 48, s.penLoc);
    mem_.write16(portPtr + 52, static_cast<uint16_t>(s.penH));
    mem_.write16(portPtr + 54, static_cast<uint16_t>(s.penW));
    mem_.write16(portPtr + 56, static_cast<uint16_t>(s.penMode));
    mem_.writeBytes(portPtr + 58, s.penPat.data(), 8);
    mem_.write16(portPtr + 66, static_cast<uint16_t>(s.pnVis));
    mem_.write16(portPtr + 68, static_cast<uint16_t>(s.txFont));
    mem_.write8(portPtr + 70, s.txFace);
    mem_.write16(portPtr + 72, static_cast<uint16_t>(s.txMode));
    mem_.write16(portPtr + 74, static_cast<uint16_t>(s.txSize));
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

uint32_t Toolbox::loadCodeSegment(int16_t segID) {
    auto it = loadedSegments_.find(segID);
    if (it != loadedSegments_.end()) return it->second;

    const ResourceEntry* res = appResources_.find(fourCC("CODE"), segID);
    if (!res || res->data.size() < 4) return 0;

    // Detect System 7 dcmp-compressed CODE resource (magic 0xA89F6572)
    if (res->data.size() >= 12 && res->data[0] == 0xA8 && res->data[1] == 0x9F &&
        res->data[2] == 0x65 && res->data[3] == 0x72) {
        cpu_.lastError = "CODE " + std::to_string(segID) + " uses System 7 dcmp resource compression";
        return 0;
    }

    // Standard Classic Mac CODE segment has a 4-byte header (offset to first JT entry, num entries).
    // MPW / THINK C / CodeWarrior 32-bit "far model" CODE segments start with 0xFFFF and use a 40-byte header.
    size_t hdrLen = 4;
    if (res->data.size() >= 40 && res->data[0] == 0xFF && res->data[1] == 0xFF) {
        hdrLen = 40;
    }
    uint32_t codeLen = static_cast<uint32_t>(res->data.size() - hdrLen);
    uint32_t codeAddr = mem_.newPtr(codeLen + 16, true);
    if (!codeAddr) return 0;
    mem_.writeBytes(codeAddr, res->data.data() + hdrLen, codeLen);
    loadedSegments_[segID] = codeAddr;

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

bool Toolbox::launchApplication(const std::string& appName, const ResourceFork& rsrc, std::string& errorMsg) {
    const ResourceEntry* code0 = rsrc.find(fourCC("CODE"), 0);
    if (!code0 || code0->data.size() < 16) {
        errorMsg = "Application has no valid CODE 0 resource.";
        return false;
    }

    stopApplication();

    // Inspect hidden 'HRES' capability header: keep Hi-Res (1024x684) if present,
    // or automatically fall back to Classic 512x342 for legacy apps (restoring on exit)!
    HiResHeader hres{};
    bool hasHres = HiResHeader::detectInResourceFork(rsrc, hres) &&
                   ((hres.flags & HiResHeader::FLAG_SUPPORTS_HIRES) != 0);
    appHasHiResHeader_ = hasHres;
    savedDesktopHiRes_ = qd_.hiResMode();
    if (!hasHres && qd_.hiResMode()) {
        resolutionFallbackActive_ = true;
        qd_.setHiResMode(false);
    } else {
        resolutionFallbackActive_ = false;
    }

    mem_.resetAppHeap();
    cpu_.reset();
    trapLog_.clear();
    resLoadEnabled_ = true;
    appResources_ = rsrc;
    appName_ = appName;
    mem_.writePString(lm::CurApName, appName, 31);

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
    mem_.writeBytes(jtAddr_, code0->data.data() + 16, jtSize_);

    int16_t scrW = static_cast<int16_t>(mem_.screenWidth());
    int16_t scrH = static_cast<int16_t>(mem_.screenHeight());

    // Create default screen GrafPort & synthetic Color QuickDraw GDevice + PixMap
    screenPort_ = mem_.newPtr(108, true);
    initGrafPortStruct(screenPort_, {0, 0, scrH, scrW}, {0, 0, scrH, scrW});
    currentPort_ = screenPort_;

    mainPixMapHandle_ = mem_.newHandle(50, true);
    if (mainPixMapHandle_) {
        uint32_t pm = mem_.derefHandle(mainPixMapHandle_);
        mem_.write32(pm + 0, mem_.screenBase());
        mem_.write16(pm + 4, static_cast<uint16_t>(0x8000u | mem_.screenRowBytes()));
        mem_.writeRect(pm + 6, {0, 0, scrH, scrW});
        mem_.write16(pm + 28, qd_.colorMode() ? 8 : 1); // pixelSize (8-bit indexed / 1-bit)
        mem_.write16(pm + 30, 1);                       // cmpCount
        mem_.write16(pm + 32, qd_.colorMode() ? 8 : 1); // cmpSize
    }
    mainGDeviceHandle_ = mem_.newHandle(62, true);
    if (mainGDeviceHandle_) {
        uint32_t gd = mem_.derefHandle(mainGDeviceHandle_);
        mem_.write16(gd + 0, 1);                      // gdRefNum
        mem_.write16(gd + 4, 0);                      // gdType (clutType)
        mem_.write16(gd + 14, qd_.colorMode() ? 0xB801 : 0xB800); // gdFlags (mainScreen+screenDevice+deviceActive+color)
        mem_.write32(gd + 22, mainPixMapHandle_);     // gdPMap
        mem_.writeRect(gd + 34, {0, 0, scrH, scrW});  // gdRect
    }

    // Set essential low-memory globals for System 7 apps
    mem_.write16(lm::ROM85, qd_.colorMode() ? 0x3FFF : 0x7FFF);
    mem_.write32(0x02A6, HEAP_BASE);   // SysZone
    mem_.write32(0x031A, 0x00FFFFFFu); // Lo3Bytes
    mem_.write16(0x0900, 2);           // CurApRefNum
    mem_.write16(0x0934, static_cast<uint16_t>(jtOff)); // CurJTOffset
    mem_.write16(0x0936, 0);           // CurPageOption
    mem_.write16(lm::CurMap, 2);       // CurMap
    mem_.write32(0x0130, HEAP_END);    // ApplLimit
    mem_.write32(0x0114, HEAP_END);    // HeapEnd
    uint32_t grayRgnH = createRectRegion({20, 0, scrH, scrW}); // GrayRgn (desktop minus menu bar)
    mem_.write32(lm::GrayRgn, grayRgnH);
    uint32_t appParmH = mem_.newHandle(4, true); // AppParmHandle (0 Finder files)
    mem_.write32(0x0AEC, appParmH);

    // Preload CODE 1 so first jump table entry is ready immediately (and LoadSeg still works for any other segment!)
    uint32_t seg1 = loadCodeSegment(1);
    if (!seg1) {
        errorMsg = "Application has no valid CODE 1 segment.";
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

    // Entry point is jump table entry 0 + 2 (either 0x3F3C ... _LoadSeg or patched 0x4EF9 JMP target)
    cpu_.pc = jtAddr_ + 2;
    cpu_.halted = false;
    appRunning_ = true;

    // Paint clean classic desktop & empty menu bar before app initializes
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
    if (const ResourceEntry* c0 = appResources_.find(fourCC("CODE"), 0); c0 && c0->data.size() >= 16) {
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
        const ResourceEntry* res = appResources_.find(fourCC("CODE"), sid);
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
        if (const ResourceEntry* r = appResources_.find(fourCC(tag), 0)) {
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
    if (menus_.empty()) {
        if (qd_.colorMode()) qd_.drawRainbowApple(12, 4);
        else qd_.drawStringAt(12, 13, std::string(1, static_cast<char>(CHAR_APPLE_LOGO)));
        qd_.drawStringAt(34, 13, appName_.empty() ? "Application" : appName_);
    } else {
        for (size_t i = 0; i < menus_.size(); ++i) {
            const auto& m = menus_[i];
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
}

void Toolbox::drawAppChrome() {
    GrafState saved = qd_.state();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    drawAppMenuBar();
    qd_.drawDesktopCorners();
    qd_.state() = saved;
}

void Toolbox::redrawDesktopAndWindows() {
    GrafState saved = qd_.state();
    qd_.resetClip();
    qd_.setOrigin(0, 0);
    int16_t scrW = static_cast<int16_t>(mem_.screenWidth());
    int16_t scrH = static_cast<int16_t>(mem_.screenHeight());
    if (qd_.colorMode()) {
        qd_.fillPatternColor({20, 0, scrH, scrW}, QuickDraw::PAT_GRAY, {74, 108, 168}, {132, 162, 206});
    } else {
        qd_.fillRect({20, 0, scrH, scrW}, QuickDraw::PAT_GRAY);
    }
    HLEWindow* fw = frontWindow();
    for (auto& w : windows_) {
        if (!w.visible) continue;
        if (findDialogByPtr(w.ptr)) {
            drawDialog(w.ptr);
        } else {
            qd_.drawWindowFrame(w.contentRect, w.title, (&w == fw), w.hasGoAway, (w.procID == 0 || w.procID == 8));
        }
        w.needsUpdate = true;
    }
    drawAppMenuBar();
    qd_.state() = saved;
}

void Toolbox::tickFrame(int maxInstructions) {
    ticks_++;
    mem_.write32(lm::Ticks, ticks_);
    uint32_t macTime = static_cast<uint32_t>(std::time(nullptr)) + 2082844800u;
    mem_.write32(lm::Time, macTime);

    if (!appRunning_) return;
    if (cpu_.halted) {
        if (!cpu_.lastError.empty() && !crashDialogDrawn_) {
            appCrashed_ = true;
            drawCrashDialog();
        }
        return;
    }

    consecutiveNullEvents_ = 0;
    idleYieldFrame_ = false;

    if (isSpeedUnlocked()) {
        // HRES Mode: Unlock the 16 MHz throttle! Run at full host speed up to a 12ms 60Hz frame budget,
        // yielding cleanly if the app goes idle polling GetNextEvent with no pending events.
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(12);
        while (appRunning_ && !cpu_.halted && !idleYieldFrame_) {
            cpu_.run(16384);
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

    if (appRunning_ && cpu_.halted && !cpu_.lastError.empty() && !crashDialogDrawn_) {
        appCrashed_ = true;
        drawCrashDialog();
    }
    qd_.drawDesktopCorners();
}

void Toolbox::drawCrashDialog() {
    crashDialogDrawn_ = true;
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
    if (!trapLog_.empty()) {
        const auto& lt = trapLog_.back();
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
    web_.endScrollbarDrag();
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
    if (buttonDown && web_.isDraggingScrollbar()) {
        web_.handleScrollbarDrag(y);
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

void Toolbox::postKeyDown(uint8_t ascii, uint8_t macKeyCode, uint16_t modifiers) {
    // Allow Cmd/Ctrl+C/X/V directly into focused HTML inputs inside native 68k MacWeb!
    if ((modifiers & 0x0100u) != 0 && web_.hasFocusedInput()) {
        uint8_t lo = (ascii >= 'A' && ascii <= 'Z') ? static_cast<uint8_t>(ascii + 32) : ascii;
        if (lo == 'c') {
            std::string s = web_.copyFocusedInput();
            if (!s.empty()) setHostClipboardText(s);
            return;
        }
        if (lo == 'x') {
            std::string s = web_.cutFocusedInput();
            if (!s.empty()) setHostClipboardText(s);
            return;
        }
        if (lo == 'v') {
            web_.pasteIntoFocusedInput(getHostClipboardText());
            return;
        }
    }
    MacEvent ev;
    ev.what = keyDown;
    ev.message = (static_cast<uint32_t>(macKeyCode) << 8) | ascii;
    ev.when = ticks_;
    ev.where = mousePos_;
    ev.modifiers = modifiers | (mouseBtnDown_ ? 0 : 0x0080u);
    events_.push_back(ev);
}

void Toolbox::postKeyUp(uint8_t ascii, uint8_t macKeyCode, uint16_t modifiers) {
    MacEvent ev;
    ev.what = keyUp;
    ev.message = (static_cast<uint32_t>(macKeyCode) << 8) | ascii;
    ev.when = ticks_;
    ev.where = mousePos_;
    ev.modifiers = modifiers | (mouseBtnDown_ ? 0 : 0x0080u);
    events_.push_back(ev);
}

void Toolbox::handleTrap(uint16_t op) {
    // Log trap for live 68000 debugger (keep last 200 entries; deduplicate idle _ModalDialog re-polls)
    uint32_t trapPC = (cpu_.pc - 2) & 0x00FFFFFFu;
    if (!(op == 0xA991 && !trapLog_.empty() && trapLog_.back().trap == 0xA991 && trapLog_.back().pc == trapPC)) {
        if (trapLog_.size() >= 200) trapLog_.pop_front();
        trapLog_.push_back({trapPC, op, trapName(op), {}});
    }

    // If invoked via our synthetic ROM trap trampoline table (ROM_BASE + 0x10000..0x13FFF)
    // by an app doing _GetTrapAddress + JSR (A0), pop the JSR return address before running
    // a Pascal-stack Toolbox trap and return directly to it afterward!
    bool viaRomTrampoline = (trapPC >= ROM_BASE + 0x10000u && trapPC < ROM_BASE + 0x14000u);
    uint32_t savedTrampRet = 0;

    // OS Traps: bit 11 == 0 (0xA000..0xA7FF) — register-based, never touch stack!
    if ((op & 0x0800) == 0) {
        if (handleOSTrap(op)) return;
        cpu_.d[0] = 0; // Safe noErr fallback for unhandled register-based OS traps
        return;
    } else {
        if (viaRomTrampoline) {
            savedTrampRet = cpu_.pop32();
        }
        bool handled = handleQuickDrawTrap(op) ||
                       handleWindowTrap(op) ||
                       handleMenuTrap(op) ||
                       handleEventTrap(op) ||
                       handleResourceTrap(op) ||
                       handleControlDialogTrap(op) ||
                       handleUtilityTrap(op);
        if (handled) {
            if (viaRomTrampoline && !cpu_.halted) {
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

    switch (base) {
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
            if (!trapLog_.empty()) {
                char db[64];
                std::snprintf(db, sizeof(db), "h=$%06X (*=$%06X)", cpu_.a[0] & 0xFFFFFFu, mem_.derefHandle(cpu_.a[0]));
                trapLog_.back().detail = db;
            }
            return true;
        case 0xA02A: // _HUnlock
            mem_.hUnlock(cpu_.a[0]);
            cpu_.d[0] = 0;
            return true;
        case 0xA02E: // _BlockMove
            mem_.blockMove(cpu_.a[0], cpu_.a[1], cpu_.d[0]);
            cpu_.d[0] = 0;
            return true;
        case 0xA02F: { // _PostEvent
            MacEvent ev;
            ev.what = static_cast<uint16_t>(cpu_.a[0] & 0xFFFF);
            ev.message = cpu_.d[0];
            ev.when = ticks_;
            ev.where = mousePos_;
            ev.modifiers = curModifiers_;
            events_.push_back(ev);
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA032: // _FlushEvents
            events_.clear();
            cpu_.d[0] = 0;
            return true;
        case 0xA036: // _MoreMasters (OS trap)
            cpu_.d[0] = 0;
            return true;
        case 0xA03B: // _Delay
            cpu_.d[0] = ticks_ + cpu_.a[0];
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
                mem_.write16(rec + 6, 1);      // env68000
                mem_.write8(rec + 8, 0);       // hasFPU = false
                mem_.write8(rec + 9, qd_.colorMode() ? 1 : 0); // hasColorQD
                mem_.write16(rec + 10, 1);     // keyBoardType
            }
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA0AD: { // _Gestalt
            uint32_t sel = cpu_.d[0];
            uint32_t resp = 0;
            bool known = true;
            if (sel == fourCC("sysv")) resp = 0x0755; // Mac OS 7.5.5
            else if (sel == fourCC("mach")) resp = qd_.colorMode() ? 6 : 4; // Mac II / Mac Plus
            else if (sel == fourCC("proc")) resp = 1; // 68000
            else if (sel == fourCC("qdrw")) resp = qd_.colorMode() ? 0x0100 : 0; // Color QuickDraw vs Original QD
            else if (sel == fourCC("lram")) resp = RAM_SIZE;
            else if (sel == fourCC("ram ")) resp = RAM_SIZE;
            else if (sel == fourCC("fpu ")) resp = 0; // No FPU
            else if (sel == fourCC("snd ")) resp = 0x0001; // Basic sound
            else if (sel == fourCC("os  ")) resp = 0x0000;
            else if (sel == fourCC("addr")) resp = 0x00000007; // 32-bit addressing active & capable
            else if (sel == fourCC("fs  ")) resp = 0x0003;
            else if (sel == fourCC("kbd ")) resp = 1;
            else if (sel == fourCC("hres")) resp = (mem_.screenWidth() << 16) | (mem_.screenHeight() & 0xFFFFu);
            else if (sel == fourCC("clk ")) resp = isSpeedUnlocked() ? 0xFFFFFFFFu : 16000000u;
            else known = false;
            cpu_.a[0] = resp;
            cpu_.d[0] = known ? 0u : static_cast<uint32_t>(-5551); // gestaltUndefSelectorErr
            return true;
        }
        case 0xA046: // _GetTrapAddress
        case 0xA093: { // _NGetTrapAddress(D0=trapNum) -> A0=addr
            uint16_t tnum = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
            bool isToolbox = (op & 0x0400) != 0 || (tnum & 0x0800) != 0 || (tnum >= 0x100 && tnum < 0x800);
            uint16_t fullOp = (tnum >= 0xA000) ? tnum : static_cast<uint16_t>((isToolbox ? 0xA800u : 0xA000u) | (tnum & 0x03FFu));
            if (fullOp == 0xA89F || std::strcmp(trapName(fullOp), "_UnknownTrap") == 0) {
                cpu_.a[0] = ROM_BASE + 0x1FFFCu; // _Unimplemented sentinel (contains RTS)!
            } else {
                // Points directly to our clean-room [0xAxxx, RTS] trampoline in synthetic ROM!
                cpu_.a[0] = ROM_BASE + 0x10000u + static_cast<uint32_t>(fullOp & 0x0FFFu) * 4u;
            }
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA047: // _SetTrapAddress
        case 0xA092: // _NSetTrapAddress
            cpu_.d[0] = 0;
            return true;
        case 0xA055: // _StripAddress(D0) -> D0 (24-bit clean)
            cpu_.d[0] &= 0x00FFFFFFu;
            return true;
        case 0xA05D: // _SwapMMUMode(D0) -> D0 (previous mode = 0/24-bit)
            cpu_.d[0] = 0;
            return true;
        case 0xA098: // _HWPriv / _FlushInstructionCache
        case 0xA02C: // _InitApplZone
        case 0xA02D: // _SetApplLimit
        case 0xA01B: // _SetZone
        case 0xA040: // _ReserveMem
        case 0xA049: // _HPurge
        case 0xA04A: // _HNoPurge
        case 0xA064: // _MoveHHi
            cpu_.d[0] = 0;
            return true;
        case 0xA01A: // _GetZone -> A0
            cpu_.a[0] = mem_.read32(lm::TheZone);
            cpu_.d[0] = 0;
            return true;
        case 0xA04C: // _CompactMem -> D0 = maxBlock
        case 0xA04D: // _PurgeMem
            cpu_.d[0] = mem_.maxBlock();
            return true;
        case 0xA020: // _SetPtrSize
            cpu_.d[0] = 0;
            return true;
        case 0xA02B: // _EmptyHandle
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
        case 0xA03C: { // _CmpString / _EqualString
            uint16_t len1 = static_cast<uint16_t>((cpu_.d[0] >> 16) & 0xFFFF);
            uint16_t len2 = static_cast<uint16_t>(cpu_.d[0] & 0xFFFF);
            bool eq = (len1 == len2);
            for (uint16_t i = 0; eq && i < len1; ++i) {
                uint8_t c1 = mem_.read8(cpu_.a[0] + i);
                uint8_t c2 = mem_.read8(cpu_.a[1] + i);
                if ((op & 0x0400) == 0) { // case-insensitive unless bit 10 set
                    if (c1 >= 'a' && c1 <= 'z') c1 -= 32;
                    if (c2 >= 'a' && c2 <= 'z') c2 -= 32;
                }
                if (c1 != c2) eq = false;
            }
            cpu_.d[0] = eq ? 0u : 1u;
            return true;
        }
        case 0xA054: { // _UprString
            uint16_t len = static_cast<uint16_t>(cpu_.d[0] & 0xFFFF);
            for (uint16_t i = 0; i < len; ++i) {
                uint8_t c = mem_.read8(cpu_.a[0] + i);
                if (c >= 'a' && c <= 'z') mem_.write8(cpu_.a[0] + i, static_cast<uint8_t>(c - 32));
            }
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA000: // _Open
        case 0xA002: // _Read
        case 0xA003: // _Write
        case 0xA00C: // _GetFileInfo
        case 0xA060: // _HFSDispatch
            cpu_.d[0] = static_cast<uint32_t>(-43); // fnfErr
            return true;
        case 0xA007: { // _GetVInfo(A0=ParamBlockPtr)
            uint32_t pb = cpu_.a[0] & 0x00FFFFFFu;
            if (pb) {
                uint32_t namePtr = mem_.read32(pb + 18);
                if (namePtr) mem_.writePString(namePtr, "Macintosh HD", 27);
                mem_.write16(pb + 22, static_cast<uint16_t>(-1)); // ioVRefNum
                mem_.write16(pb + 34, 8192);                      // ioVNmAlBlks
                mem_.write32(pb + 36, 512);                       // ioVAlBlkSiz
                mem_.write16(pb + 48, 4096);                      // ioVFrBlk
            }
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA014: { // _GetVol(A0=ParamBlockPtr)
            uint32_t pb = cpu_.a[0] & 0x00FFFFFFu;
            if (pb) {
                uint32_t namePtr = mem_.read32(pb + 18);
                if (namePtr) mem_.writePString(namePtr, "Macintosh HD", 27);
                mem_.write16(pb + 22, static_cast<uint16_t>(-1)); // ioVRefNum
            }
            cpu_.d[0] = 0;
            return true;
        }
        case 0xA001: // _Close
        case 0xA004: // _Control
        case 0xA005: // _Status
        case 0xA011: // _GetEOF
        case 0xA012: // _SetEOF
        case 0xA015: // _SetVol
        case 0xA018: // _GetFPos
        case 0xA044: // _SetFPos
        case 0xA051: // _ReadXPRam
        case 0xA052: // _WriteXPRam
        case 0xA06E: // _SlotManager
            cpu_.d[0] = 0;
            return true;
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
                mem_.readBytes(p, qd_.state().backPat.data(), 8);
                syncPortFromQuickDraw(currentPort_);
            }
            return true;
        }
        case 0xA893: { // _MoveTo(h, v)
            int16_t v = static_cast<int16_t>(cpu_.pop16());
            int16_t h = static_cast<int16_t>(cpu_.pop16());
            syncQuickDrawFromPort(currentPort_);
            qd_.moveTo(h, v);
            syncPortFromQuickDraw(currentPort_);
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
            if (p) mem_.readBytes(p, qd_.state().penPat.data(), 8);
            syncPortFromQuickDraw(currentPort_);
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
            int w = BitmapFonts::stringWidth(qd_.state().txFont, mem_.readPString(p), qd_.state().txFace);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(w));
            return true;
        }
        case 0xA88D: { // _CharWidth(ch) -> int16
            uint8_t ch = static_cast<uint8_t>(cpu_.pop16() & 0xFF);
            syncQuickDrawFromPort(currentPort_);
            int w = BitmapFonts::charWidth(qd_.state().txFont, ch, qd_.state().txFace);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(w));
            return true;
        }
        case 0xA88B: { // _GetFontInfo(VAR info)
            uint32_t p = cpu_.pop32();
            syncQuickDrawFromPort(currentPort_);
            if (p) {
                mem_.write16(p + 0, static_cast<uint16_t>(BitmapFonts::fontAscent(qd_.state().txFont)));
                mem_.write16(p + 2, static_cast<uint16_t>(BitmapFonts::fontDescent(qd_.state().txFont)));
                mem_.write16(p + 4, 10); // widMax
                mem_.write16(p + 6, 2);  // leading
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
        case 0xA8EC: { // _CopyBits(srcBits, dstBits, srcRect, dstRect, mode, maskRgn)
            /*uint32_t maskRgn =*/ cpu_.pop32();
            int16_t mode = static_cast<int16_t>(cpu_.pop16());
            uint32_t dstRectPtr = cpu_.pop32();
            uint32_t srcRectPtr = cpu_.pop32();
            uint32_t dstBitsPtr = cpu_.pop32();
            uint32_t srcBitsPtr = cpu_.pop32();
            syncQuickDrawFromPort(currentPort_);
            qd_.copyBits(
                mem_.read32(srcBitsPtr), static_cast<int16_t>(mem_.read16(srcBitsPtr + 4)), mem_.readRect(srcBitsPtr + 6),
                mem_.read32(dstBitsPtr), static_cast<int16_t>(mem_.read16(dstBitsPtr + 4)), mem_.readRect(dstBitsPtr + 6),
                mem_.readRect(srcRectPtr), mem_.readRect(dstRectPtr), mode
            );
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
        // QuickDraw Picture Traps (0xA8F3..0xA8F7)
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
        case 0xA8F4: { // _PicComment(kind: int16, dataSize: int16, dataHandle: Handle)
            cpu_.pop32(); cpu_.pop16(); cpu_.pop16();
            return true;
        }
        case 0xA8F5: // _ClosePicture()
            return true;
        case 0xA8F6: { // _DrawPicture(myPicture: PicHandle, dstRect: Rect*)
            /*uint32_t dstRect =*/ cpu_.pop32();
            /*uint32_t picH =*/ cpu_.pop32();
            return true;
        }
        case 0xA8F7: { // _KillPicture(myPicture: PicHandle)
            uint32_t picH = cpu_.pop32();
            if (picH) mem_.disposeHandle(picH);
            return true;
        }
        // Color QuickDraw / GDevice / Palette / Port Helpers
        case 0xAA00: // _OpenCPort(port)
        case 0xAA01: { // _InitCPort(port)
            uint32_t port = cpu_.pop32();
            int16_t scrW = static_cast<int16_t>(mem_.screenWidth());
            int16_t scrH = static_cast<int16_t>(mem_.screenHeight());
            initGrafPortStruct(port, {0, 0, scrH, scrW}, {0, 0, scrH, scrW});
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
                MacRect b = mem_.readRect(currentPort_ + 8);
                int16_t bw = static_cast<int16_t>(b.width());
                int16_t bh = static_cast<int16_t>(b.height());
                mem_.writeRect(currentPort_ + 8, {static_cast<int16_t>(-topG), static_cast<int16_t>(-leftG),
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
                MacRect b = mem_.readRect(currentPort_ + 8);
                mem_.writeRect(currentPort_ + 8, {static_cast<int16_t>(b.top + dv), static_cast<int16_t>(b.left + dh),
                                                  static_cast<int16_t>(b.bottom + dv), static_cast<int16_t>(b.right + dh)});
                mem_.writeRect(currentPort_ + 16, {v, h, static_cast<int16_t>(pr.bottom + dv), static_cast<int16_t>(pr.right + dh)});
                syncQuickDrawFromPort(currentPort_);
            }
            return true;
        }
        case 0xAA29: // _GetDeviceList() -> GDHandle
        case 0xAA2A: // _GetMainDevice() -> GDHandle
        case 0xAA32: { // _GetGDevice() -> GDHandle
            mem_.write32(cpu_.a[7], mainGDeviceHandle_);
            return true;
        }
        case 0xAA27: { // _GetMaxDevice(globalRect) -> GDHandle
            cpu_.pop32();
            mem_.write32(cpu_.a[7], mainGDeviceHandle_);
            return true;
        }
        case 0xAA2B: { // _GetNextDevice(curDevice) -> GDHandle
            cpu_.pop32();
            mem_.write32(cpu_.a[7], 0);
            return true;
        }
        case 0xAA31: { // _SetGDevice(gd)
            cpu_.pop32();
            return true;
        }
        case 0xAA2C: { // _TestDeviceAttribute(gdh, attribute) -> Boolean
            int16_t attr = static_cast<int16_t>(cpu_.pop16());
            cpu_.pop32();
            bool has = (attr == 0 && qd_.colorMode()) || attr == 11 || attr == 13 || attr == 15;
            mem_.write16(cpu_.a[7], has ? 0x0100 : 0x0000);
            return true;
        }
        case 0xAA19: { // _GetForeColor(color: RGBColor*)
            uint32_t ptr = cpu_.pop32();
            if (ptr) {
                RGBColor c = qd_.state().foreColor;
                mem_.write16(ptr + 0, static_cast<uint16_t>(c.r * 257));
                mem_.write16(ptr + 2, static_cast<uint16_t>(c.g * 257));
                mem_.write16(ptr + 4, static_cast<uint16_t>(c.b * 257));
            }
            return true;
        }
        case 0xAA1A: { // _GetBackColor(color: RGBColor*)
            uint32_t ptr = cpu_.pop32();
            if (ptr) {
                RGBColor c = qd_.state().backColor;
                mem_.write16(ptr + 0, static_cast<uint16_t>(c.r * 257));
                mem_.write16(ptr + 2, static_cast<uint16_t>(c.g * 257));
                mem_.write16(ptr + 4, static_cast<uint16_t>(c.b * 257));
            }
            return true;
        }
        case 0xAA02: { cpu_.pop32(); return true; } // _CloseCPort(port)
        case 0xAA03: { // _NewPixMap() -> PixMapHandle
            mem_.write32(cpu_.a[7], mem_.newHandle(50, true));
            return true;
        }
        case 0xAA04: { // _DisposPixMap(pm)
            uint32_t h = cpu_.pop32();
            if (h) mem_.disposeHandle(h);
            return true;
        }
        case 0xAA05: { // _CopyPixMap(srcPM, dstPM)
            uint32_t dst = cpu_.pop32();
            uint32_t src = cpu_.pop32();
            uint32_t sp = mem_.derefHandle(src), dp = mem_.derefHandle(dst);
            if (sp && dp) mem_.blockMove(sp, dp, 50);
            return true;
        }
        case 0xAA06: { // _SetCPortPix(pm)
            uint32_t pm = cpu_.pop32();
            if (currentPort_) mem_.write32(currentPort_ + 2, pm);
            return true;
        }
        case 0xAA2F: { // _NewGDevice(refNum, mode) -> GDHandle
            cpu_.pop32(); cpu_.pop16();
            mem_.write32(cpu_.a[7], mem_.newHandle(62, true));
            return true;
        }
        case 0xAA30: { // _DisposGDevice(gdh)
            uint32_t h = cpu_.pop32();
            if (h && h != mainGDeviceHandle_) mem_.disposeHandle(h);
            return true;
        }
        case 0xAA90: return true; // _InitPalettes()
        case 0xAA91: { // _NewPalette(entries, srcColors, srcUsage, srcTolerance) -> PaletteHandle
            cpu_.pop16(); cpu_.pop16(); cpu_.pop32(); cpu_.pop16();
            mem_.write32(cpu_.a[7], mem_.newHandle(32, true));
            return true;
        }
        case 0xAA92: { // _GetNewPalette(paletteID) -> PaletteHandle
            int16_t id = static_cast<int16_t>(cpu_.pop16());
            uint32_t h = loadResourceHandle(fourCC("pltt"), id);
            if (!h) h = mem_.newHandle(32, true);
            mem_.write32(cpu_.a[7], h);
            return true;
        }
        case 0xAA93: { uint32_t h = cpu_.pop32(); if (h) mem_.disposeHandle(h); return true; } // _DisposePalette
        case 0xAA94: { cpu_.pop32(); return true; } // _ActivatePalette(srcWindow)
        case 0xAA95: { cpu_.pop16(); cpu_.pop32(); cpu_.pop32(); return true; } // _SetPalette(dstWindow, srcPalette, cUpdates)
        case 0xAA96: { cpu_.pop32(); mem_.write32(cpu_.a[7], 0); return true; } // _GetPalette(srcWindow) -> PaletteHandle
        case 0xAA97: // _PmForeColor(dstEntry)
        case 0xAA98: { cpu_.pop16(); return true; } // _PmBackColor(dstEntry)
        case 0xAA99: { cpu_.pop32(); cpu_.pop16(); cpu_.pop32(); return true; } // _AnimateEntry(dstWin, dstEntry, srcRGB)
        case 0xAA9A: { cpu_.pop16(); cpu_.pop16(); cpu_.pop16(); cpu_.pop32(); cpu_.pop32(); return true; } // _AnimatePalette
        case 0xAA9B: { uint32_t rgb = cpu_.pop32(); cpu_.pop16(); cpu_.pop32(); if (rgb) mem_.zeroBytes(rgb, 6); return true; } // _GetEntryColor
        case 0xAA9C: { cpu_.pop32(); cpu_.pop16(); cpu_.pop32(); return true; } // _SetEntryColor
        case 0xAA9D: { uint32_t tol = cpu_.pop32(); uint32_t usg = cpu_.pop32(); cpu_.pop16(); cpu_.pop32(); if (usg) mem_.write16(usg, 0); if (tol) mem_.write16(tol, 0); return true; } // _GetEntryUsage
        case 0xAA9E: { cpu_.pop16(); cpu_.pop16(); cpu_.pop16(); cpu_.pop32(); return true; } // _SetEntryUsage
        case 0xAA9F: { cpu_.pop16(); cpu_.pop16(); cpu_.pop32(); cpu_.pop32(); return true; } // _CTab2Palette
        case 0xAAA0: { cpu_.pop32(); cpu_.pop32(); return true; } // _Palette2CTab
        case 0xAAA1: { cpu_.pop16(); cpu_.pop16(); cpu_.pop16(); cpu_.pop32(); cpu_.pop32(); return true; } // _CopyPalette
        case 0xAB1D: { // _QDExtensions (Offscreen GWorld): D0 high word = param bytes, low word = selector
            uint16_t paramBytes = static_cast<uint16_t>((cpu_.d[0] >> 16) & 0xFFFFu);
            uint16_t sel = static_cast<uint16_t>(cpu_.d[0] & 0xFFFFu);
            switch (sel) {
                case 0x0000: { // NewGWorld(VAR offscreenGWorld, pixelDepth, boundsRect, cTable, aGDevice, flags) -> QDErr
                    cpu_.pop32(); cpu_.pop32(); cpu_.pop32();
                    uint32_t rectPtr = cpu_.pop32();
                    int16_t depth = static_cast<int16_t>(cpu_.pop16());
                    uint32_t gwPtrOut = cpu_.pop32();
                    MacRect bounds = rectPtr ? mem_.readRect(rectPtr) : MacRect{0, 0, 342, 512};
                    int w = std::max(1, bounds.width());
                    int h = std::max(1, bounds.height());
                    int bpp = (depth > 0) ? depth : (qd_.colorMode() ? 8 : 1);
                    uint32_t rowBytes = static_cast<uint32_t>(((w * bpp + 31) / 32) * 4);
                    uint32_t pixBuf = mem_.newPtr(rowBytes * static_cast<uint32_t>(h), true);
                    uint32_t pmH = mem_.newHandle(50, true);
                    if (pmH) {
                        uint32_t pm = mem_.derefHandle(pmH);
                        mem_.write32(pm + 0, pixBuf);
                        mem_.write16(pm + 4, static_cast<uint16_t>(0x8000u | (rowBytes & 0x3FFFu)));
                        mem_.writeRect(pm + 6, bounds);
                        mem_.write16(pm + 28, static_cast<uint16_t>(bpp));
                        mem_.write16(pm + 30, 1);
                        mem_.write16(pm + 32, static_cast<uint16_t>(bpp));
                    }
                    uint32_t gw = mem_.newPtr(108, true);
                    if (gw) {
                        initGrafPortStruct(gw, bounds, bounds);
                        mem_.write32(gw + 2, pmH);
                        mem_.write16(gw + 6, 0xC000u); // CGrafPort version flag
                    }
                    if (gwPtrOut) mem_.write32(gwPtrOut, gw);
                    mem_.write16(cpu_.a[7], gw ? 0 : static_cast<uint16_t>(-108));
                    break;
                }
                case 0x0001: { cpu_.pop32(); mem_.write16(cpu_.a[7], 0x0100u); break; } // LockPixels -> true
                case 0x0002: { cpu_.pop32(); break; }                                   // UnlockPixels
                case 0x0003: { cpu_.a[7] += paramBytes; mem_.write32(cpu_.a[7], 0); break; } // UpdateGWorld -> 0
                case 0x0004: { uint32_t gw = cpu_.pop32(); if (gw) mem_.disposePtr(gw); break; } // DisposeGWorld
                case 0x0005: { // GetGWorld(VAR port, VAR gdh)
                    uint32_t gdhOut = cpu_.pop32();
                    uint32_t portOut = cpu_.pop32();
                    if (portOut) mem_.write32(portOut, currentPort_);
                    if (gdhOut) mem_.write32(gdhOut, mainGDeviceHandle_);
                    break;
                }
                case 0x0006: { // SetGWorld(port, gdh)
                    cpu_.pop32();
                    uint32_t port = cpu_.pop32();
                    if (port) currentPort_ = port;
                    break;
                }
                case 0x000D: { cpu_.pop32(); mem_.write32(cpu_.a[7], 0x00800000u); break; } // GetPixelsState
                case 0x000F: { // GetPixBaseAddr(pm) -> Ptr
                    uint32_t pm = cpu_.pop32();
                    uint32_t base = pm ? mem_.read32(mem_.derefHandle(pm)) : 0;
                    mem_.write32(cpu_.a[7], base);
                    break;
                }
                case 0x0012: { cpu_.pop32(); mem_.write32(cpu_.a[7], mainGDeviceHandle_); break; } // GetGWorldDevice
                case 0x0013: { cpu_.pop32(); mem_.write16(cpu_.a[7], 0x0100u); break; }            // QDDone -> true
                case 0x0014: { mem_.write32(cpu_.a[7], 0x00000130u); break; }                      // OffscreenVersion
                case 0x0016: { cpu_.pop32(); mem_.write16(cpu_.a[7], 0x0000u); break; }            // PixMap32Bit -> false
                case 0x0017: { // GetGWorldPixMap(gw) -> PixMapHandle
                    uint32_t gw = cpu_.pop32();
                    uint32_t pm = (gw && (mem_.read16(gw + 6) & 0xC000u) == 0xC000u) ? mem_.read32(gw + 2) : mainPixMapHandle_;
                    mem_.write32(cpu_.a[7], pm);
                    break;
                }
                default: {
                    cpu_.a[7] += paramBytes;
                    break;
                }
            }
            return true;
        }
        // Mac OS 7.5.5 HLE Web Browser Extension Traps (0xAE00..0xAE07 — non-conflicting!)
        case 0xAE00: { // _WebNavigate(urlPStringPtr)
            uint32_t strPtr = cpu_.pop32();
            std::string url = mem_.readPString(strPtr);
            if (url == "@back") web_.goBack();
            else if (url == "@forward") web_.goForward();
            else if (url == "@home") web_.goHome();
            else if (url == "@reload") web_.reload();
            else web_.navigate(url);
            return true;
        }
        case 0xAE01: { // _WebRender(viewportRectPtr)
            uint32_t rPtr = cpu_.pop32();
            web_.poll();
            syncQuickDrawFromPort(currentPort_);
            web_.render(mem_.readRect(rPtr), true);
            return true;
        }
        case 0xAE02: { // _WebClick(localPtLong, viewportRectPtr)
            uint32_t rPtr = cpu_.pop32();
            uint32_t ptVal = cpu_.pop32();
            int16_t lv = static_cast<int16_t>((ptVal >> 16) & 0xFFFF);
            int16_t lh = static_cast<int16_t>(ptVal & 0xFFFF);
            MacRect vp = mem_.readRect(rPtr);
            if (vp.contains(lh, lv)) {
                web_.handleClick(lh - vp.left, lv - vp.top, vp, true);
            }
            return true;
        }
        case 0xAE03: { // _WebScroll(deltaY: int16)
            int16_t dy = static_cast<int16_t>(cpu_.pop16());
            web_.scrollBy(dy);
            return true;
        }
        case 0xAE04: { // _WebGetURL(outPStringPtr)
            uint32_t strPtr = cpu_.pop32();
            if (strPtr) mem_.writePString(strPtr, web_.currentUrl(), 62);
            return true;
        }
        case 0xAE05: { // _WebToggleJS()
            web_.setJsEnabled(!web_.jsEnabled());
            web_.reload();
            return true;
        }
        case 0xAE06: { // _WebGetStatus(outPStringPtr)
            uint32_t strPtr = cpu_.pop32();
            if (strPtr) mem_.writePString(strPtr, web_.statusText(), 62);
            return true;
        }
        case 0xAE07: { // _WebKey(ascii: int16) -> D0 = 1 if consumed by focused HTML input, 0 otherwise
            uint8_t ch = static_cast<uint8_t>(cpu_.pop16() & 0xFF);
            bool used = web_.hasFocusedInput() && web_.handleKeyDown(ch, false, false);
            cpu_.d[0] = used ? 1u : 0u;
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
        case 0xA850: // _InitCursor
        case 0xA852: // _HideCursor
        case 0xA853: // _ShowCursor
        case 0xA856: // _ObscureCursor
            return true;
        case 0xA851: cpu_.pop32(); return true; // _SetCursor(crsr)
        case 0xA854: { cpu_.pop32(); cpu_.pop32(); return true; } // _ShieldCursor(shieldRect, offsetPt)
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
        case 0xA8FB: // _MapRect(VAR r, srcRect, dstRect)
        case 0xA8FC: // _MapRgn(rgn, srcRect, dstRect)
        case 0xA8FD: { cpu_.pop32(); cpu_.pop32(); cpu_.pop32(); return true; } // _MapPoly
        case 0xA886: { // _TextWidth(textBuf, firstByte, byteCount) -> int16
            int16_t count = static_cast<int16_t>(cpu_.pop16());
            int16_t first = static_cast<int16_t>(cpu_.pop16());
            uint32_t buf  = cpu_.pop32();
            std::string s;
            if (buf && count > 0) {
                s.reserve(static_cast<size_t>(count));
                for (int16_t i = 0; i < count; ++i) {
                    s.push_back(static_cast<char>(mem_.read8(buf + static_cast<uint32_t>(first + i))));
                }
            }
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(BitmapFonts::stringWidth(qd_.state().txFont, s)));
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
        case 0xAA07: { mem_.write32(cpu_.a[7], mem_.newHandle(28, true)); return true; } // _NewPixPat() -> PixPatHandle
        case 0xAA08: { uint32_t h = cpu_.pop32(); if (h) mem_.disposeHandle(h); return true; } // _DisposPixPat
        case 0xAA0A: // _PenPixPat(ppat)
        case 0xAA0B: { cpu_.pop32(); return true; } // _BackPixPat(ppat)
        case 0xAA0C: { int16_t id = static_cast<int16_t>(cpu_.pop16()); mem_.write32(cpu_.a[7], loadResourceHandle(fourCC("ppat"), id)); return true; }
        case 0xAA0D: { cpu_.pop32(); cpu_.pop32(); return true; } // _MakeRGBPat(ppat, myColor)
        case 0xAA16: { cpu_.pop32(); cpu_.pop16(); cpu_.pop16(); return true; } // _SetCPixel(h, v, cPix)
        case 0xAA17: { uint32_t p = cpu_.pop32(); cpu_.pop16(); cpu_.pop16(); if (p) mem_.zeroBytes(p, 6); return true; } // _GetCPixel
        case 0xAA1B: { int16_t id = static_cast<int16_t>(cpu_.pop16()); mem_.write32(cpu_.a[7], loadResourceHandle(fourCC("crsr"), id)); return true; } // _GetCCursor
        case 0xAA1C: { cpu_.pop32(); return true; } // _SetCCursor
        case 0xAA1E: { int16_t id = static_cast<int16_t>(cpu_.pop16()); mem_.write32(cpu_.a[7], loadResourceHandle(fourCC("cicn"), id)); return true; } // _GetCIcon
        case 0xAA1F: { cpu_.pop32(); cpu_.pop32(); return true; } // _PlotCIcon(theRect, theIcon)
        case 0xAA21: // _OpColor(color)
        case 0xAA22: { cpu_.pop32(); return true; } // _HiliteColor(color)
        case 0xAA24: // _DisposeCTable
        case 0xAA25: // _DisposCIcon
        case 0xAA26: { uint32_t h = cpu_.pop32(); if (h) mem_.disposeHandle(h); return true; } // _DisposCCursor
        case 0xAA28: { mem_.write32(cpu_.a[7], 0x00000401u); return true; } // _GetCTSeed() -> long
        case 0xAA2D: { cpu_.pop16(); cpu_.pop16(); cpu_.pop32(); return true; } // _SetDeviceAttribute(gdh, attr, val)
        case 0xAA2E: { cpu_.pop32(); cpu_.pop32(); cpu_.pop16(); return true; } // _InitGDevice(qdRefNum, mode, gdh)
        case 0xAA33: { cpu_.pop32(); mem_.write32(cpu_.a[7], 0); return true; } // _RGB2Index(color) -> long
        case 0xAA34: { uint32_t c = cpu_.pop32(); cpu_.pop32(); if (c) mem_.zeroBytes(c, 6); return true; } // _Index2Color(idx, color)
        case 0xAA42: { // _GetCTable(ctID) -> CTabHandle
            cpu_.pop16();
            uint32_t h = mem_.newHandle(16, true);
            if (h) {
                uint32_t p = mem_.derefHandle(h);
                mem_.write32(p + 0, 0x00000401u); // ctSeed
                mem_.write16(p + 4, 0);           // ctFlags
                mem_.write16(p + 6, 0);           // ctSize (1 entry - 1)
            }
            mem_.write32(cpu_.a[7], h);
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
            int32_t col = static_cast<int32_t>(cpu_.pop32());
            qd_.setForeColor(QuickDraw::quickDrawOldColor(col));
            return true;
        }
        case 0xA863: { // _BackColor(color: LongInt)
            int32_t col = static_cast<int32_t>(cpu_.pop32());
            qd_.setBackColor(QuickDraw::quickDrawOldColor(col));
            return true;
        }
        case 0xAA14: { // _RGBForeColor(color: RGBColor*)
            uint32_t ptr = cpu_.pop32();
            if (ptr) {
                RGBColor c{
                    static_cast<uint8_t>(mem_.read16(ptr + 0) >> 8),
                    static_cast<uint8_t>(mem_.read16(ptr + 2) >> 8),
                    static_cast<uint8_t>(mem_.read16(ptr + 4) >> 8)
                };
                qd_.setForeColor(c);
            }
            return true;
        }
        case 0xAA15: { // _RGBBackColor(color: RGBColor*)
            uint32_t ptr = cpu_.pop32();
            if (ptr) {
                RGBColor c{
                    static_cast<uint8_t>(mem_.read16(ptr + 0) >> 8),
                    static_cast<uint8_t>(mem_.read16(ptr + 2) >> 8),
                    static_cast<uint8_t>(mem_.read16(ptr + 4) >> 8)
                };
                qd_.setBackColor(c);
            }
            return true;
        }
        case 0xA8FE: // _InitFonts
            return true;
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
        case 0xA927: // _InvalRgn(badRgn)
        case 0xA929: { cpu_.pop32(); return true; } // _ValidRgn(goodRgn)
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

            uint32_t wPtr = wStorage ? wStorage : mem_.newPtr(156, true);
            MacRect content = mem_.readRect(boundsPtr);
            MacRect localPort = {0, 0, static_cast<int16_t>(content.height()), static_cast<int16_t>(content.width())};
            MacRect portBounds = {
                static_cast<int16_t>(-content.top),
                static_cast<int16_t>(-content.left),
                static_cast<int16_t>(static_cast<int>(mem_.screenHeight()) - content.top),
                static_cast<int16_t>(static_cast<int>(mem_.screenWidth()) - content.left)
            };
            initGrafPortStruct(wPtr, portBounds, localPort);

            HLEWindow w;
            w.ptr = wPtr;
            w.contentRect = content;
            w.title = mem_.readPString(titlePtr);
            w.visible = visible;
            w.hilited = true;
            w.hasGoAway = goAway;
            w.procID = procID;
            w.refCon = refCon;
            w.needsUpdate = true;

            for (auto& existing : windows_) existing.hilited = false;
            windows_.push_back(w);
            mem_.write32(lm::WindowList, wPtr);

            if (visible) {
                redrawDesktopAndWindows();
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

            const ResourceEntry* res = appResources_.find(fourCC("WIND"), winID);
            MacRect content = {44, 40, 290, 470};
            std::string title = "Untitled";
            int16_t procID = 0;
            bool visible = true;
            bool goAway = true;

            if (res && res->data.size() >= 18) {
                auto rd16 = [&](size_t o) -> int16_t {
                    return static_cast<int16_t>((res->data[o] << 8) | res->data[o + 1]);
                };
                content.top    = rd16(0);
                content.left   = rd16(2);
                content.bottom = rd16(4);
                content.right  = rd16(6);
                procID = rd16(8);
                visible = (rd16(10) != 0);
                goAway  = (rd16(12) != 0);
                if (res->data.size() > 18) {
                    uint8_t tlen = res->data[18];
                    if (static_cast<size_t>(19 + tlen) <= res->data.size()) {
                        title.assign(reinterpret_cast<const char*>(&res->data[19]), tlen);
                    }
                }
            }

            uint32_t wPtr = wStorage ? wStorage : mem_.newPtr(156, true);
            MacRect localPort = {0, 0, static_cast<int16_t>(content.height()), static_cast<int16_t>(content.width())};
            MacRect portBounds = {
                static_cast<int16_t>(-content.top),
                static_cast<int16_t>(-content.left),
                static_cast<int16_t>(static_cast<int>(mem_.screenHeight()) - content.top),
                static_cast<int16_t>(static_cast<int>(mem_.screenWidth()) - content.left)
            };
            initGrafPortStruct(wPtr, portBounds, localPort);

            HLEWindow w;
            w.ptr = wPtr;
            w.contentRect = content;
            w.title = title;
            w.visible = visible;
            w.hilited = true;
            w.hasGoAway = goAway;
            w.procID = procID;
            w.needsUpdate = true;

            for (auto& existing : windows_) existing.hilited = false;
            windows_.push_back(w);
            mem_.write32(lm::WindowList, wPtr);
            if (visible) redrawDesktopAndWindows();

            mem_.write32(cpu_.a[7], wPtr);
            return true;
        }

        case 0xA914: // _DisposWindow
        case 0xA92D: { // _CloseWindow
            uint32_t wPtr = cpu_.pop32() & 0x00FFFFFFu;
            windows_.erase(std::remove_if(windows_.begin(), windows_.end(),
                [wPtr](const HLEWindow& w) { return w.ptr == wPtr; }), windows_.end());
            if (op == 0xA914) mem_.disposePtr(wPtr);
            redrawDesktopAndWindows();
            return true;
        }

        case 0xA915: { // _ShowWindow
            uint32_t wPtr = cpu_.pop32();
            if (auto* d = findDialogByPtr(wPtr)) d->visible = true;
            if (auto* w = findWindowByPtr(wPtr)) { w->visible = true; redrawDesktopAndWindows(); }
            return true;
        }
        case 0xA916: { // _HideWindow
            uint32_t wPtr = cpu_.pop32();
            if (auto* d = findDialogByPtr(wPtr)) d->visible = false;
            if (auto* w = findWindowByPtr(wPtr)) { w->visible = false; redrawDesktopAndWindows(); }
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
                redrawDesktopAndWindows();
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
                mem_.writeRect(wPtr + 8, pb);
                if (front) {
                    HLEWindow copy = *w;
                    windows_.erase(std::remove_if(windows_.begin(), windows_.end(),
                                                  [wPtr](const HLEWindow& x) { return x.ptr == wPtr; }),
                                   windows_.end());
                    windows_.push_back(copy);
                }
                redrawDesktopAndWindows();
                if (findDialogByPtr(wPtr)) drawDialog(wPtr);
            }
            return true;
        }
        case 0xA91D: { // _SizeWindow(win, w, h, fUpdate)
            cpu_.pop16(); // fUpdate
            int16_t nh = static_cast<int16_t>(cpu_.pop16());
            int16_t nw = static_cast<int16_t>(cpu_.pop16());
            uint32_t wPtr = cpu_.pop32();
            if (auto* w = findWindowByPtr(wPtr)) {
                w->contentRect.right = static_cast<int16_t>(w->contentRect.left + nw);
                w->contentRect.bottom = static_cast<int16_t>(w->contentRect.top + nh);
                mem_.writeRect(wPtr + 16, {0, 0, nh, nw});
                if (auto* d = findDialogByPtr(wPtr)) d->bounds = w->contentRect;
                redrawDesktopAndWindows();
            }
            return true;
        }
        case 0xA92B: { // _GrowWindow(win, startPt, bBox) -> long
            cpu_.pop32(); cpu_.pop32(); cpu_.pop32();
            mem_.write32(cpu_.a[7], 0);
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

            if (v < 20) {
                part = inMenuBar;
            } else {
                for (auto it = windows_.rbegin(); it != windows_.rend(); ++it) {
                    if (!it->visible) continue;
                    MacRect titleBar = {
                        static_cast<int16_t>(it->contentRect.top - 19),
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
        case 0xA925: { // _DragWindow(win, startPt, boundsRect)
            /*uint32_t boundsPtr =*/ cpu_.pop32();
            uint32_t startPt = cpu_.pop32();
            uint32_t wPtr = cpu_.pop32();
            int16_t sv = static_cast<int16_t>((startPt >> 16) & 0xFFFF);
            int16_t sh = static_cast<int16_t>(startPt & 0xFFFF);
            if (auto* w = findWindowByPtr(wPtr)) {
                int16_t dh = mousePos_.h - sh;
                int16_t dv = mousePos_.v - sv;
                w->contentRect.left += dh;
                w->contentRect.right += dh;
                w->contentRect.top = std::max<int16_t>(39, static_cast<int16_t>(w->contentRect.top + dv));
                w->contentRect.bottom = static_cast<int16_t>(w->contentRect.top + mem_.readRect(wPtr + 16).height());
                MacRect portBounds = {
                    static_cast<int16_t>(-w->contentRect.top),
                    static_cast<int16_t>(-w->contentRect.left),
                    static_cast<int16_t>(static_cast<int>(mem_.screenHeight()) - w->contentRect.top),
                    static_cast<int16_t>(static_cast<int>(mem_.screenWidth()) - w->contentRect.left)
                };
                mem_.writeRect(wPtr + 8, portBounds);
                redrawDesktopAndWindows();
            }
            return true;
        }
        case 0xA922: { // _BeginUpdate(win)
            uint32_t wPtr = cpu_.pop32();
            if (auto* w = findWindowByPtr(wPtr)) {
                w->needsUpdate = false;
                GrafState saved = qd_.state();
                qd_.resetClip();
                qd_.setOrigin(0, 0);
                qd_.drawWindowFrame(w->contentRect, w->title, (w == frontWindow()), w->hasGoAway, false);
                qd_.state() = saved;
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
            cpu_.pop32();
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
    }
    return false;
}

bool Toolbox::handleMenuTrap(uint16_t op) {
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
            mem_.write16(mem_.derefHandle(h), static_cast<uint16_t>(menuID));
            HLEMenu m;
            m.handle = h;
            m.menuID = menuID;
            m.title = mem_.readPString(titlePtr);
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
                            HLEMenuItem it;
                            if (itemStr[0] == '(') { it.enabled = false; itemStr.erase(0, 1); }
                            size_t slash = itemStr.find('/');
                            if (slash != std::string::npos && slash + 1 < itemStr.size()) {
                                it.cmdKey = itemStr[slash + 1];
                                itemStr = itemStr.substr(0, slash);
                            }
                            it.isSeparator = (!itemStr.empty() && itemStr[0] == '-');
                            it.text = itemStr;
                            m.items.push_back(it);
                        }
                        pos = sep + 1;
                    }
                    break;
                }
            }
            return true;
        }
        case 0xA935: { // _InsertMenu(menu, beforeID)
            cpu_.pop16();
            cpu_.pop32();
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
        case 0xA93D: { // _MenuSelect(startPt) -> long (menuID<<16 | item)
            uint32_t ptVal = cpu_.pop32();
            int16_t h = static_cast<int16_t>(ptVal & 0xFFFF);
            uint32_t result = 0;
            int x = 10;
            for (const auto& m : menus_) {
                int w = BitmapFonts::stringWidth(FONT_CHICAGO, m.title);
                if (h >= x - 6 && h <= x + w + 6 && !m.items.empty()) {
                    // For simple click on menu bar in 68k app, pick first enabled item (e.g., Quit or About)
                    result = (static_cast<uint32_t>(static_cast<uint16_t>(m.menuID)) << 16) | 1u;
                    break;
                }
                x += w + 14;
            }
            mem_.write32(cpu_.a[7], result);
            return true;
        }
        case 0xA93E: { // _MenuKey(ch) -> long
            char ch = static_cast<char>(cpu_.pop16() & 0xFF);
            if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
            uint32_t result = 0;
            for (const auto& m : menus_) {
                for (size_t i = 0; i < m.items.size(); ++i) {
                    char k = m.items[i].cmdKey;
                    if (k >= 'a' && k <= 'z') k = static_cast<char>(k - 'a' + 'A');
                    if (k == ch && ch != 0) {
                        result = (static_cast<uint32_t>(static_cast<uint16_t>(m.menuID)) << 16) | static_cast<uint32_t>(i + 1);
                        break;
                    }
                }
                if (result) break;
            }
            mem_.write32(cpu_.a[7], result);
            return true;
        }
        case 0xA93B: { mem_.write32(cpu_.a[7], mem_.newHandle(8, true)); return true; } // _GetMenuBar() -> Handle
        case 0xA93C: { cpu_.pop32(); return true; } // _SetMenuBar(menuList)
        case 0xA9C0: { cpu_.pop16(); mem_.write32(cpu_.a[7], mem_.newHandle(8, true)); return true; } // _GetNewMBar(menuBarID)
        case 0xA943: { uint32_t m = cpu_.pop32(); cpu_.pop16(); cpu_.pop32(); if (m) mem_.write16(m, 0); return true; } // _GetItemMark
        case 0xA944: { cpu_.pop16(); cpu_.pop16(); cpu_.pop32(); return true; } // _SetItemMark
        case 0xA946: { uint32_t s = cpu_.pop32(); cpu_.pop16(); cpu_.pop32(); if (s) mem_.writePString(s, ""); return true; } // _GetItem
        case 0xA947: { cpu_.pop32(); cpu_.pop16(); cpu_.pop32(); return true; } // _SetItem
        case 0xA84E: { uint32_t c = cpu_.pop32(); cpu_.pop16(); cpu_.pop32(); if (c) mem_.write16(c, 0); return true; } // _GetItemCmd
        case 0xA84F: { cpu_.pop16(); cpu_.pop16(); cpu_.pop32(); return true; } // _SetItemCmd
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
            menus_.erase(std::remove_if(menus_.begin(), menus_.end(),
                                        [mid](const HLEMenu& m) { return m.menuID == mid; }),
                         menus_.end());
            return true;
        }
        case 0xA939: // _EnableItem(theMenu, item)
        case 0xA93A: { // _DisableItem(theMenu, item)
            int16_t item = static_cast<int16_t>(cpu_.pop16());
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& m : menus_) {
                if (m.handle == h && item >= 1 && item <= static_cast<int16_t>(m.items.size())) {
                    m.items[static_cast<size_t>(item - 1)].enabled = (op == 0xA939);
                    break;
                }
            }
            return true;
        }
        case 0xA945: { // _CheckItem(theMenu, item, checked)
            bool chk = (cpu_.pop16() & 0xFF00) != 0;
            int16_t item = static_cast<int16_t>(cpu_.pop16());
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& m : menus_) {
                if (m.handle == h && item >= 1 && item <= static_cast<int16_t>(m.items.size())) {
                    m.items[static_cast<size_t>(item - 1)].checked = chk;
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
                mem_.write16(mem_.derefHandle(h), static_cast<uint16_t>(id));
            }
            bool exists = false;
            for (const auto& m : menus_) if (m.handle == h) { exists = true; break; }
            if (!exists) {
                HLEMenu m;
                m.handle = h;
                m.menuID = id;
                if (const ResourceEntry* res = appResources_.find(fourCC("MENU"), id); res && res->data.size() >= 15) {
                    m.menuID = static_cast<int16_t>((static_cast<uint16_t>(res->data[0]) << 8) | res->data[1]);
                    uint8_t tlen = res->data[14];
                    if (15u + tlen <= res->data.size()) {
                        m.title.assign(reinterpret_cast<const char*>(&res->data[15]), tlen);
                    }
                    size_t pos = 15u + tlen;
                    while (pos < res->data.size()) {
                        uint8_t ilen = res->data[pos++];
                        if (ilen == 0 || pos + ilen + 4 > res->data.size()) break;
                        HLEMenuItem it;
                        it.text.assign(reinterpret_cast<const char*>(&res->data[pos]), ilen);
                        it.isSeparator = (!it.text.empty() && it.text[0] == '-');
                        pos += ilen;
                        it.cmdKey = static_cast<char>(res->data[pos + 1]);
                        pos += 4;
                        m.items.push_back(it);
                    }
                }
                menus_.push_back(std::move(m));
            }
            mem_.write32(cpu_.a[7], h);
            return true;
        }
        case 0xA94A: { // _PlotIcon(theRect, theIcon)
            uint32_t iconH = cpu_.pop32();
            uint32_t rectP = cpu_.pop32();
            if (iconH && rectP) {
                uint32_t ip = mem_.derefHandle(iconH);
                if (ip && mem_.getHandleSize(iconH) >= 128) {
                    MacRect r = mem_.readRect(rectP);
                    uint8_t iconBits[128];
                    mem_.readBytes(ip, iconBits, 128);
                    qd_.drawIcon32(iconBits, nullptr, r.left, r.top, false);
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
            if (op == 0xA860) {
                cpu_.pop32(); // mouseRgn
                cpu_.pop32(); // sleep
            }
            uint32_t evPtr = cpu_.pop32();
            uint16_t mask  = cpu_.pop16();

            MacEvent out;
            out.what = nullEvent;
            out.when = ticks_;
            out.where = mousePos_;
            out.modifiers = curModifiers_;
            bool gotEvent = false;

            // Check queued user events first
            for (auto it = events_.begin(); it != events_.end(); ++it) {
                if ((mask & (1u << it->what)) != 0) {
                    out = *it;
                    if (op != 0xA971) events_.erase(it);
                    gotEvent = true;
                    break;
                }
            }

            // If no user event, synthesize updateEvt for any dirty window!
            if (!gotEvent && (mask & (1u << updateEvt))) {
                for (auto& w : windows_) {
                    if (w.visible && w.needsUpdate) {
                        out.what = updateEvt;
                        out.message = w.ptr;
                        out.when = ticks_;
                        out.where = mousePos_;
                        out.modifiers = curModifiers_;
                        gotEvent = true;
                        break;
                    }
                }
            }

            writeEventRecord(evPtr, out);
            mem_.write16(cpu_.a[7], gotEvent ? 0x0100 : 0x0000);
            if (gotEvent) {
                consecutiveNullEvents_ = 0;
            } else {
                consecutiveNullEvents_++;
                if (consecutiveNullEvents_ >= 4) idleYieldFrame_ = true;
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
            return true;
        }
        case 0xA976: { // _GetKeys(VAR theKeys)
            uint32_t p = cpu_.pop32();
            if (p) mem_.zeroBytes(p, 16);
            return true;
        }
        case 0xA9B3: { cpu_.pop32(); cpu_.pop32(); return true; } // _SystemClick
        case 0xA9B4: return true; // _SystemTask
        case 0xA9B2: { cpu_.pop32(); mem_.write16(cpu_.a[7], 0x0000); return true; } // _SystemEvent
    }
    return false;
}

uint32_t Toolbox::loadResourceHandle(uint32_t type, int16_t id) {
    ResourceEntry* e = appResources_.find(type, id);
    if (!e) {
        mem_.write16(lm::ResErr, static_cast<uint16_t>(-192)); // resNotFound
        return 0;
    }
    if (!e->handle) {
        if (!resLoadEnabled_) {
            e->handle = mem_.newEmptyHandle();
            if (e->handle) mem_.hSetState(e->handle, 0x20u); // resource bit
        } else {
            e->handle = mem_.newHandle(static_cast<uint32_t>(e->data.size()), false);
            if (e->handle) {
                mem_.writeBytes(mem_.derefHandle(e->handle), e->data.data(), static_cast<uint32_t>(e->data.size()));
                mem_.hSetState(e->handle, 0x20u); // resource bit
            }
        }
    } else if (resLoadEnabled_ && mem_.derefHandle(e->handle) == 0) {
        if (mem_.setHandleSize(e->handle, static_cast<uint32_t>(e->data.size()))) {
            mem_.writeBytes(mem_.derefHandle(e->handle), e->data.data(), static_cast<uint32_t>(e->data.size()));
        }
    }
    mem_.write16(lm::ResErr, 0);
    return e->handle;
}

bool Toolbox::handleResourceTrap(uint16_t op) {
    switch (op) {
        case 0xA994: { // _CurResFile() -> int16
            mem_.write16(cpu_.a[7], 2);
            return true;
        }
        case 0xA998: { cpu_.pop16(); return true; } // _UseResFile(refNum)
        case 0xA9A4: { cpu_.pop32(); mem_.write16(cpu_.a[7], 2); return true; } // _HomeResFile(theResource) -> int16
        case 0xA99B: { resLoadEnabled_ = (cpu_.pop16() & 0xFF00) != 0; return true; } // _SetResLoad(load)
        case 0xA99C: // _CountResources(theType) -> int16
        case 0xA80D: { // _Count1Resources(theType) -> int16
            uint32_t type = cpu_.pop32();
            auto list = appResources_.listType(type);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(list.size()));
            return true;
        }
        case 0xA99D: // _GetIndResource(theType, index) -> Handle
        case 0xA80E: { // _Get1IndResource(theType, index) -> Handle
            int16_t idx = static_cast<int16_t>(cpu_.pop16());
            uint32_t type = cpu_.pop32();
            auto list = appResources_.listType(type);
            uint32_t h = (idx >= 1 && idx <= static_cast<int16_t>(list.size()))
                         ? loadResourceHandle(type, list[static_cast<size_t>(idx - 1)]->id) : 0;
            mem_.write32(cpu_.a[7], h);
            return true;
        }
        case 0xA9A0: // _GetResource(theType, theID) -> Handle
        case 0xA81F: { // _Get1Resource
            int16_t id = static_cast<int16_t>(cpu_.pop16());
            uint32_t type = cpu_.pop32();
            uint32_t h = loadResourceHandle(type, id);
            mem_.write32(cpu_.a[7], h);
            if (!trapLog_.empty()) {
                char db[96];
                std::string ts = fourCCToString(type);
                std::snprintf(db, sizeof(db), "'%s' #%d -> $%06X (*=$%06X, sz=%u)",
                              ts.c_str(), id, h, h ? mem_.derefHandle(h) : 0u, h ? mem_.getHandleSize(h) : 0u);
                trapLog_.back().detail = db;
            }
            return true;
        }
        case 0xA9A1: // _GetNamedResource(theType, name) -> Handle
        case 0xA820: { // _Get1NamedResource
            uint32_t namePtr = cpu_.pop32();
            uint32_t type = cpu_.pop32();
            std::string name = mem_.readPString(namePtr);
            uint32_t h = 0;
            for (const auto* e : appResources_.listType(type)) {
                if (e->name == name) { h = loadResourceHandle(type, e->id); break; }
            }
            mem_.write32(cpu_.a[7], h);
            return true;
        }
        case 0xA9BC: { // _GetPicture(picID) -> PicHandle
            int16_t id = static_cast<int16_t>(cpu_.pop16());
            mem_.write32(cpu_.a[7], loadResourceHandle(fourCC("PICT"), id));
            return true;
        }
        case 0xA9B9: { // _GetCursor(cursorID) -> CursHandle
            int16_t id = static_cast<int16_t>(cpu_.pop16());
            uint32_t h = loadResourceHandle(fourCC("CURS"), id);
            if (!h && id >= 1 && id <= 4) {
                // Standard System cursors (1=iBeam, 2=cross, 3=plus, 4=watch): return valid 68-byte Cursor handle
                h = mem_.newHandle(68, true);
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
        case 0xA992: { // _DetachResource(theResource)
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            if (h) {
                for (auto& e : appResources_.entries()) {
                    if (e.handle == h) { e.handle = 0; break; }
                }
                mem_.hSetState(h, mem_.hGetState(h) & static_cast<uint8_t>(~0x20u));
                mem_.write16(lm::ResErr, 0);
            }
            if (!trapLog_.empty()) {
                char db[48];
                std::snprintf(db, sizeof(db), "h=$%06X", h);
                trapLog_.back().detail = db;
            }
            return true;
        }
        case 0xA9A5: { // _SizeResource(theResource) -> long
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t sz = static_cast<uint32_t>(-1);
            if (h) {
                bool found = false;
                for (const auto& e : appResources_.entries()) {
                    if (e.handle == h) { sz = static_cast<uint32_t>(e.data.size()); found = true; break; }
                }
                if (!found) sz = mem_.getHandleSize(h);
                mem_.write16(lm::ResErr, 0);
            } else {
                mem_.write16(lm::ResErr, static_cast<uint16_t>(-192));
            }
            mem_.write32(cpu_.a[7], sz);
            if (!trapLog_.empty()) {
                char db[48];
                std::snprintf(db, sizeof(db), "h=$%06X -> %u", h, sz);
                trapLog_.back().detail = db;
            }
            return true;
        }
        case 0xA9A6: { // _GetResAttrs(theResource) -> int16
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            uint16_t attrs = 0;
            if (h) {
                for (const auto& e : appResources_.entries()) {
                    if (e.handle == h) { attrs = e.attrs; break; }
                }
            }
            mem_.write16(lm::ResErr, 0);
            mem_.write16(cpu_.a[7], attrs);
            if (!trapLog_.empty()) {
                char db[48];
                std::snprintf(db, sizeof(db), "h=$%06X -> $%04X", h, attrs);
                trapLog_.back().detail = db;
            }
            return true;
        }
        case 0xA9A8: { // _GetResInfo(theResource, VAR theID, VAR theType, VAR name)
            uint32_t namePtr = cpu_.pop32();
            uint32_t typePtr = cpu_.pop32();
            uint32_t idPtr   = cpu_.pop32();
            uint32_t h       = cpu_.pop32();
            for (const auto& e : appResources_.entries()) {
                if (e.handle == h && h != 0) {
                    if (idPtr) mem_.write16(idPtr, static_cast<uint16_t>(e.id));
                    if (typePtr) mem_.write32(typePtr, e.type);
                    if (namePtr) mem_.writePString(namePtr, e.name);
                    break;
                }
            }
            return true;
        }
        case 0xA997: { // _OpenResFile(fileName) -> int16 (-1 = not found)
            cpu_.pop32();
            mem_.write16(lm::ResErr, static_cast<uint16_t>(-43));
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(-1));
            return true;
        }
        case 0xA999: { cpu_.pop16(); return true; } // _UpdateResFile(refNum)
        case 0xA9A7: { // _SetResAttrs(theResource, attrs)
            uint16_t attrs = cpu_.pop16();
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            if (h) {
                for (auto& e : appResources_.entries()) {
                    if (e.handle == h) { e.attrs = static_cast<uint8_t>(attrs & 0xFFu); break; }
                }
            }
            mem_.write16(lm::ResErr, 0);
            return true;
        }
        case 0xA9A9: { cpu_.pop32(); cpu_.pop16(); cpu_.pop32(); return true; } // _SetResInfo(theResource, theID, name)
        case 0xA9AA: { cpu_.pop32(); return true; } // _ChangedResource(theResource)
        case 0xA9AB: { cpu_.pop32(); cpu_.pop16(); cpu_.pop32(); cpu_.pop32(); return true; } // _AddResource
        case 0xA9AC: { cpu_.pop32(); return true; } // _RmveResource
        case 0xA9C1: // _UniqueID(theType) -> int16
        case 0xA810: { cpu_.pop32(); mem_.write16(cpu_.a[7], 128); return true; } // _Unique1ID
        case 0xA81A: { cpu_.pop16(); cpu_.pop32(); cpu_.pop32(); cpu_.pop16(); mem_.write16(cpu_.a[7], static_cast<uint16_t>(-1)); return true; } // _HOpenResFile
        case 0xA9F6: { cpu_.pop16(); mem_.write16(cpu_.a[7], 0); return true; } // _GetResFileAttrs
        case 0xA9F7: { cpu_.pop16(); cpu_.pop16(); return true; } // _SetResFileAttrs
        case 0xA99A: { cpu_.pop16(); return true; } // _CloseResFile(refNum)
        case 0xA9A2: { // _LoadResource(theResource)
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            if (h) {
                for (auto& e : appResources_.entries()) {
                    if (e.handle == h) {
                        if (mem_.derefHandle(h) == 0) {
                            if (mem_.setHandleSize(h, static_cast<uint32_t>(e.data.size()))) {
                                mem_.writeBytes(mem_.derefHandle(h), e.data.data(), static_cast<uint32_t>(e.data.size()));
                            }
                        }
                        mem_.write16(lm::ResErr, 0);
                        break;
                    }
                }
            }
            if (!trapLog_.empty()) {
                char db[48];
                std::snprintf(db, sizeof(db), "h=$%06X (*=$%06X)", h, h ? mem_.derefHandle(h) : 0u);
                trapLog_.back().detail = db;
            }
            return true;
        }
        case 0xA9A3: { // _ReleaseResource(theResource)
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            if (h) {
                for (auto& e : appResources_.entries()) {
                    if (e.handle == h) { e.handle = 0; break; }
                }
                mem_.disposeHandle(h);
                mem_.write16(lm::ResErr, 0);
            }
            return true;
        }
        case 0xA9AF: { // _ResError() -> int16
            mem_.write16(cpu_.a[7], mem_.read16(lm::ResErr));
            return true;
        }
        case 0xA9F0: { // _LoadSeg(segID)
            int16_t segID = static_cast<int16_t>(cpu_.pop16());
            // cpu_.pc points right after 0xA9F0 inside the 8-byte jump table entry (cpu_.pc - 8).
            // The caller's return address MUST remain untouched on the stack!
            uint32_t jtEntry = cpu_.pc - 8;
            bool fromJT = (jtAddr_ != 0 && jtEntry >= jtAddr_ && jtEntry + 8 <= jtAddr_ + jtSize_);
            uint16_t entryOffset = fromJT ? mem_.read16(jtEntry) : 0;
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
        case 0xA9F1: { cpu_.pop32(); return true; } // _UnloadSeg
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
            if (apRefNumPtr) mem_.write16(apRefNumPtr, 2); // CurApRefNum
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
                if (const ResourceEntry* cr = appResources_.find(fourCC("CNTL"), resID); cr && cr->data.size() >= 23) {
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
            controls_.push_back(ctl);
        } else if (baseType == 32 && dlen >= 2) {
            int16_t resID = static_cast<int16_t>((static_cast<uint16_t>(data[pos]) << 8) | data[pos + 1]);
            it.handle = loadResourceHandle(fourCC("ICON"), resID);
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
    initGrafPortStruct(dlgPtr, portBounds, localPort);
    mem_.write16(dlgPtr + 108, 2); // windowKind = dialogKind (2)
    mem_.write8(dlgPtr + 110, visible ? 1 : 0);
    mem_.write8(dlgPtr + 111, 1); // hilited
    mem_.write8(dlgPtr + 112, goAway ? 1 : 0);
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
        }
    }
    qd_.drawDesktopCorners();
    qd_.state() = saved;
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
            if (const ResourceEntry* res = appResources_.find(fourCC("DLOG"), dlgID); res && res->data.size() >= 20) {
                auto rd16 = [&](size_t o) -> int16_t {
                    return static_cast<int16_t>((static_cast<uint16_t>(res->data[o]) << 8) | res->data[o + 1]);
                };
                auto rd32 = [&](size_t o) -> uint32_t {
                    return (static_cast<uint32_t>(res->data[o]) << 24) | (static_cast<uint32_t>(res->data[o+1]) << 16) |
                           (static_cast<uint32_t>(res->data[o+2]) << 8) | res->data[o+3];
                };
                bounds = {rd16(0), rd16(2), rd16(4), rd16(6)};
                procID = rd16(8);
                visible = res->data[10] != 0;
                goAway = res->data[12] != 0;
                refCon = rd32(14);
                itemsID = rd16(18);
                if (res->data.size() > 20) {
                    uint8_t tlen = res->data[20];
                    if (21u + tlen <= res->data.size()) {
                        title.assign(reinterpret_cast<const char*>(&res->data[21]), tlen);
                    }
                }
            }
            const ResourceEntry* ditlRes = appResources_.find(fourCC("DITL"), itemsID);
            uint32_t itemsH = loadResourceHandle(fourCC("DITL"), itemsID);
            uint32_t dlgPtr = createDialogInternal(dStorage, bounds, title, visible, procID, goAway,
                                                   refCon, itemsH, ditlRes ? &ditlRes->data : nullptr);
            mem_.write32(cpu_.a[7], dlgPtr);
            if (!trapLog_.empty()) {
                char db[64];
                std::snprintf(db, sizeof(db), "DLOG #%d (DITL #%d) -> $%06X", dlgID, itemsID, dlgPtr);
                trapLog_.back().detail = db;
            }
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
                drawDialog(dlg->ptr);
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
                        for (size_t i = 0; i < dlg->items.size(); ++i) {
                            const auto& it = dlg->items[i];
                            bool disabled = (it.itemType & 0x80) != 0;
                            int baseType = it.itemType & 0x7F;
                            bool clickable = !disabled || (baseType == 4 || baseType == 5 || baseType == 6 || baseType == 7);
                            if (!it.hidden && clickable && it.box.contains(lx, ly)) {
                                hitItem = static_cast<int16_t>(i + 1);
                                break;
                            }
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
                return true;
            }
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
            cpu_.pop32(); // filterProc
            cpu_.pop16(); // alertID
            beepPending_ = true;
            mem_.write16(cpu_.a[7], 1); // OK button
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
            uint32_t winP   = cpu_.pop32();
            uint32_t h = mem_.newHandle(40, true);
            HLEControl c;
            c.handle = h; c.windowPtr = winP; c.visible = vis;
            c.value = val; c.minVal = minV; c.maxVal = maxV; c.procID = procID; c.refCon = refCon;
            if (rectP) c.rect = mem_.readRect(rectP);
            if (titleP) c.title = mem_.readPString(titleP);
            controls_.push_back(c);
            mem_.write32(cpu_.a[7], h);
            return true;
        }
        case 0xA9BE: { // _GetNewControl(controlID, owner) -> ControlHandle
            uint32_t winP = cpu_.pop32();
            cpu_.pop16(); // controlID
            uint32_t h = mem_.newHandle(40, true);
            HLEControl c; c.handle = h; c.windowPtr = winP;
            controls_.push_back(c);
            mem_.write32(cpu_.a[7], h);
            return true;
        }
        case 0xA955: { // _DisposControl(theControl)
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            controls_.erase(std::remove_if(controls_.begin(), controls_.end(),
                                           [h](const HLEControl& c) { return c.handle == h; }),
                            controls_.end());
            if (h) mem_.disposeHandle(h);
            return true;
        }
        case 0xA956: { // _KillControls(theWindow)
            uint32_t w = cpu_.pop32() & 0x00FFFFFFu;
            controls_.erase(std::remove_if(controls_.begin(), controls_.end(),
                                           [w](const HLEControl& c) { return (c.windowPtr & 0x00FFFFFFu) == w; }),
                            controls_.end());
            return true;
        }
        case 0xA953: { cpu_.pop32(); cpu_.pop32(); return true; } // _UpdtControl(theWindow, updateRgn)
        case 0xA95A: { // _GetCRefCon(theControl) -> long
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t rc = 0;
            for (const auto& c : controls_) if (c.handle == h) { rc = c.refCon; break; }
            mem_.write32(cpu_.a[7], rc);
            return true;
        }
        case 0xA95B: { // _SetCRefCon(theControl, data)
            uint32_t rc = cpu_.pop32();
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& c : controls_) if (c.handle == h) { c.refCon = rc; break; }
            return true;
        }
        case 0xA960: { // _GetCtlValue(theControl) -> int16
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            int16_t v = 0;
            for (const auto& c : controls_) if (c.handle == h) { v = c.value; break; }
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(v));
            return true;
        }
        case 0xA963: { // _SetCtlValue(theControl, theValue)
            int16_t v = static_cast<int16_t>(cpu_.pop16());
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            for (auto& c : controls_) if (c.handle == h) { c.value = v; break; }
            return true;
        }
        case 0xA966: { cpu_.pop32(); cpu_.pop32(); mem_.write16(cpu_.a[7], 0); return true; } // _TestControl
        case 0xA967: { cpu_.pop16(); cpu_.pop32(); cpu_.pop32(); cpu_.pop32(); cpu_.pop32(); return true; } // _DragControl
        case 0xA968: { // _TrackControl(theControl, startPt, actionProc) -> int16
            cpu_.pop32(); // actionProc
            cpu_.pop32(); // startPt
            uint32_t h = cpu_.pop32() & 0x00FFFFFFu;
            int16_t part = 0;
            for (const auto& c : controls_) {
                if (c.handle == h) {
                    part = (c.procID == 1 || c.procID == 2) ? 11 : 10; // inCheckBox / inButton
                    break;
                }
            }
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(part));
            return true;
        }
        case 0xA969: { cpu_.pop32(); return true; } // _DrawControls
        case 0xA96A: { cpu_.pop32(); mem_.write32(cpu_.a[7], 0); return true; } // _GetCtlAction
        case 0xA96B: { cpu_.pop32(); cpu_.pop32(); return true; } // _SetCtlAction
        case 0xA96C: { // _FindControl(thePoint, theWindow, VAR theControl) -> int16
            uint32_t ctlOut = cpu_.pop32();
            uint32_t winP   = cpu_.pop32() & 0x00FFFFFFu;
            uint32_t ptVal  = cpu_.pop32();
            int16_t lv = static_cast<int16_t>((ptVal >> 16) & 0xFFFF);
            int16_t lh = static_cast<int16_t>(ptVal & 0xFFFF);
            uint32_t hitCtl = 0;
            int16_t hitPart = 0;
            for (const auto& c : controls_) {
                if ((c.windowPtr & 0x00FFFFFFu) == winP && c.visible && c.rect.contains(lh, lv)) {
                    hitCtl = c.handle;
                    hitPart = (c.procID == 1 || c.procID == 2) ? 11 : 10;
                    break;
                }
            }
            if (ctlOut) mem_.write32(ctlOut, hitCtl);
            mem_.write16(cpu_.a[7], static_cast<uint16_t>(hitPart));
            return true;
        }
        case 0xA957: // _ShowControl(theControl)
        case 0xA958: { cpu_.pop32(); return true; } // _HideControl(theControl)
        case 0xA959: // _MoveControl(theControl, h, v)
        case 0xA95C: { cpu_.pop16(); cpu_.pop16(); cpu_.pop32(); return true; } // _SizeControl(theControl, w, h)
        case 0xA95D: { cpu_.pop16(); cpu_.pop32(); return true; } // _HiliteControl(theControl, hiliteState)
        case 0xA95E: { uint32_t s = cpu_.pop32(); cpu_.pop32(); if (s) mem_.writePString(s, ""); return true; } // _GetCTitle
        case 0xA95F: { cpu_.pop32(); cpu_.pop32(); return true; } // _SetCTitle
        case 0xA961: { uint32_t h = cpu_.pop32() & 0x00FFFFFFu; int16_t v = 0; for (const auto& c : controls_) if (c.handle == h) { v = c.minVal; break; } mem_.write16(cpu_.a[7], static_cast<uint16_t>(v)); return true; }
        case 0xA962: { uint32_t h = cpu_.pop32() & 0x00FFFFFFu; int16_t v = 1; for (const auto& c : controls_) if (c.handle == h) { v = c.maxVal; break; } mem_.write16(cpu_.a[7], static_cast<uint16_t>(v)); return true; }
        case 0xA964: { int16_t v = static_cast<int16_t>(cpu_.pop16()); uint32_t h = cpu_.pop32() & 0x00FFFFFFu; for (auto& c : controls_) if (c.handle == h) { c.minVal = v; break; } return true; }
        case 0xA965: { int16_t v = static_cast<int16_t>(cpu_.pop16()); uint32_t h = cpu_.pop32() & 0x00FFFFFFu; for (auto& c : controls_) if (c.handle == h) { c.maxVal = v; break; } return true; }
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
        // TextEdit Manager
        case 0xA9CC: return true; // _TEInit
        case 0xA9D2: { // _TENew(destRect, viewRect) -> TEHandle
            cpu_.pop32(); cpu_.pop32();
            uint32_t hTE = mem_.newHandle(104, true);
            if (hTE) {
                uint32_t te = mem_.derefHandle(hTE);
                uint32_t txtH = mem_.newHandle(0, true);
                mem_.write32(te + 64, txtH); // hText
            }
            mem_.write32(cpu_.a[7], hTE);
            return true;
        }
        case 0xA9CD: { uint32_t h = cpu_.pop32(); if (h) mem_.disposeHandle(h); return true; } // _TEDispose
        case 0xA9CB: { // _TEGetText(hTE) -> CharsHandle
            uint32_t hTE = cpu_.pop32();
            uint32_t txtH = hTE ? mem_.read32(mem_.derefHandle(hTE) + 64) : 0;
            mem_.write32(cpu_.a[7], txtH);
            return true;
        }
        case 0xA9CF: { // _TESetText(text, length, hTE)
            uint32_t hTE = cpu_.pop32();
            uint32_t len = cpu_.pop32();
            uint32_t ptr = cpu_.pop32();
            if (hTE) {
                uint32_t te = mem_.derefHandle(hTE);
                uint32_t txtH = mem_.read32(te + 64);
                if (txtH && mem_.setHandleSize(txtH, len)) {
                    if (ptr && len > 0) mem_.blockMove(ptr, mem_.derefHandle(txtH), len);
                    mem_.write16(te + 60, static_cast<uint16_t>(len)); // teLength
                }
            }
            return true;
        }
        case 0xA9D0: // _TECalText
        case 0xA9D5: // _TECopy
        case 0xA9D6: // _TECut
        case 0xA9D7: // _TEDelete
        case 0xA9D8: // _TEActivate
        case 0xA9D9: // _TEDeactivate
        case 0xA9DA: // _TEIdle
        case 0xA9DB: { cpu_.pop32(); return true; } // _TEPaste
        case 0xA9D1: { cpu_.pop32(); cpu_.pop32(); cpu_.pop32(); return true; } // _TESetSelect(selStart, selEnd, hTE)
        case 0xA9D3: { cpu_.pop32(); cpu_.pop32(); return true; } // _TEUpdate(rUpdate, hTE)
        case 0xA9D4: { cpu_.pop32(); cpu_.pop16(); cpu_.pop32(); return true; } // _TEClick(pt, extend, hTE)
        case 0xA9DC: { cpu_.pop32(); cpu_.pop16(); return true; } // _TEKey(key, hTE)
        case 0xA9DD: { cpu_.pop32(); cpu_.pop16(); cpu_.pop16(); return true; } // _TEScroll(dh, dv, hTE)
        case 0xA9DE: { cpu_.pop32(); cpu_.pop32(); cpu_.pop32(); return true; } // _TEInsert(text, length, hTE)
        case 0xA9DF: { cpu_.pop32(); cpu_.pop16(); return true; } // _TESetJust(just, hTE)
        case 0xA9CE: { cpu_.pop16(); cpu_.pop32(); cpu_.pop32(); cpu_.pop32(); return true; } // _TextBox(text, length, box, just)
    }
    return false;
}

bool Toolbox::handleUtilityTrap(uint16_t op) {
    switch (op) {
        case 0xA9C8: { // _SysBeep(duration)
            cpu_.pop16();
            beepPending_ = true;
            return true;
        }
        case 0xA9E6: // _InitAllPacks
        case 0xA9E7: // _MoreMasters
            return true;
        case 0xA96E: // _Dequeue(A0=qElem, A1=qHdr) -> D0 (register-based!)
        case 0xA96F: // _Enqueue(A0=qElem, A1=qHdr) (register-based!)
            cpu_.d[0] = 0;
            return true;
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
            cpu_.pop32(); cpu_.pop32();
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
            if (chanPtr) mem_.write32(chanPtr, mem_.newPtr(64, true));
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0xA801: { // _SndDisposeChannel(chan, quietNow) -> OSErr
            cpu_.pop16(); cpu_.pop32();
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0xA804: { // _SndDoCommand(chan, cmd, noWait) -> OSErr
            cpu_.pop16(); cpu_.pop32(); cpu_.pop32();
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0xA805: { // _SndPlay(chan, sndHdl, async) -> OSErr
            cpu_.pop16(); cpu_.pop32(); cpu_.pop32();
            mem_.write16(cpu_.a[7], 0);
            return true;
        }
        case 0xA9EE: { // _Pack7 (NumToString / StringToNum)
            int16_t sel = static_cast<int16_t>(cpu_.pop16());
            if (sel == 0) { // NumToString: D0 = num, A0 = strPtr
                int32_t num = static_cast<int32_t>(cpu_.d[0]);
                mem_.writePString(cpu_.a[0], std::to_string(num));
            } else if (sel == 1) { // StringToNum: A0 = strPtr -> D0 = num
                std::string s = mem_.readPString(cpu_.a[0]);
                try { cpu_.d[0] = static_cast<uint32_t>(std::stoi(s)); } catch (...) { cpu_.d[0] = 0; }
            }
            return true;
        }
        case 0xA9F9: { // _InfoScrap() -> PScrapStuff
            if (!scrapInfoPtr_) scrapInfoPtr_ = mem_.newPtr(16, true);
            if (scrapInfoPtr_) {
                std::string cur = getHostClipboardText();
                mem_.write32(scrapInfoPtr_ + 0, static_cast<uint32_t>(cur.size())); // scrapSize
                mem_.write32(scrapInfoPtr_ + 4, 0);                                 // scrapHandle
                mem_.write16(scrapInfoPtr_ + 8, static_cast<uint16_t>(scrapCount_));
                mem_.write16(scrapInfoPtr_ + 10, 1);                                // scrapState (>0 = in memory)
                mem_.write32(scrapInfoPtr_ + 12, 0);                                // scrapName
            }
            mem_.write32(cpu_.a[7], scrapInfoPtr_);
            return true;
        }
        case 0xA9FA: // _UnloadScrap() -> long
        case 0xA9FB: { // _LoadScrap() -> long
            mem_.write32(cpu_.a[7], 0);
            return true;
        }
        case 0xA9FC: { // _ZeroScrap() -> int32 (noErr)
            scrapText_.clear();
            scrapCount_++;
            mem_.write32(cpu_.a[7], 0);
            return true;
        }
        case 0xA9FE: { // _PutScrap(length: long, theType: ResType, source: Ptr) -> long
            uint32_t srcPtr  = cpu_.pop32();
            uint32_t theType = cpu_.pop32();
            int32_t  length  = static_cast<int32_t>(cpu_.pop32());
            if (theType == fourCC("TEXT") && srcPtr && length > 0 && length <= 65536) {
                std::string hostText;
                hostText.reserve(static_cast<size_t>(length));
                for (int32_t i = 0; i < length; ++i) {
                    char ch = static_cast<char>(mem_.read8(srcPtr + static_cast<uint32_t>(i)));
                    hostText.push_back(ch == '\r' ? '\n' : ch); // Classic Mac CR -> host LF
                }
                setHostClipboardText(hostText);
            }
            mem_.write32(cpu_.a[7], 0); // noErr
            return true;
        }
        case 0xA9FD: { // _GetScrap(hDest: Handle, theType: ResType, offset: long*) -> long (byteCount or <0)
            uint32_t offPtr  = cpu_.pop32();
            uint32_t theType = cpu_.pop32();
            uint32_t hDest   = cpu_.pop32();
            if (theType != fourCC("TEXT")) {
                mem_.write32(cpu_.a[7], static_cast<uint32_t>(-102)); // noTypeErr
                return true;
            }
            std::string hostText = getHostClipboardText();
            std::string macText;
            macText.reserve(hostText.size());
            for (size_t i = 0; i < hostText.size(); ++i) {
                char ch = hostText[i];
                if (ch == '\r') {
                    if (i + 1 < hostText.size() && hostText[i + 1] == '\n') ++i;
                    macText.push_back('\r');
                } else if (ch == '\n') {
                    macText.push_back('\r'); // Host LF -> Classic Mac CR
                } else {
                    macText.push_back(ch);
                }
            }
            if (offPtr) mem_.write32(offPtr, 0);
            if (hDest) {
                if (mem_.setHandleSize(hDest, static_cast<uint32_t>(macText.size()))) {
                    uint32_t dst = mem_.derefHandle(hDest);
                    if (dst && !macText.empty()) {
                        mem_.writeBytes(dst, reinterpret_cast<const uint8_t*>(macText.data()), macText.size());
                    }
                }
            }
            mem_.write32(cpu_.a[7], static_cast<uint32_t>(macText.size()));
            return true;
        }
    }
    return false;
}

} // namespace mac
