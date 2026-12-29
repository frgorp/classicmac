#ifndef CLASSICMAC_PPC_SDK_H
#define CLASSICMAC_PPC_SDK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ClassicMac PowerPC PEF / CFM Toolbox SDK Header (clean-room, zero external deps).
 * Compatible with powerpc-linux-gnu-g++, classic CodeWarrior/MPW-style PPC targets,
 * and host-side PEF packagers / unit tests (Linux x64, Windows MinGW-w64, m68k).
 */

/* PEF container constants */
#define CM_PEF_TAG1         0x4A6F7921u /* 'Joy!' */
#define CM_PEF_TAG2         0x70656666u /* 'peff' */
#define CM_PEF_ARCH_PWPC    0x70777063u /* 'pwpc' */
#define CM_PEF_SEC_CODE     0u
#define CM_PEF_SEC_DATA     2u
#define CM_PEF_SEC_LOADER   4u

/* Pack a 4-character Macintosh ResType / OSType constant */
#define CM_FOURCC(a, b, c, d) \
    (((uint32_t)(uint8_t)(a) << 24) | ((uint32_t)(uint8_t)(b) << 16) | \
     ((uint32_t)(uint8_t)(c) << 8)  |  (uint32_t)(uint8_t)(d))

/* Classic Mac 16-bit/32-bit QuickDraw geometry & Color QuickDraw records (big-endian on PPC) */
typedef struct CMPoint {
    int16_t v;
    int16_t h;
} CMPoint;

typedef struct CMRect {
    int16_t top;
    int16_t left;
    int16_t bottom;
    int16_t right;
} CMRect;

typedef struct CMRGBColor {
    uint16_t red;
    uint16_t green;
    uint16_t blue;
} CMRGBColor;

typedef struct CMColorSpec {
    int16_t    value;
    CMRGBColor rgb;
} CMColorSpec;

typedef struct CMOffsetPair {
    int16_t offFirst;
    int16_t offSecond;
} CMOffsetPair;

typedef struct CMBatteryInfo {
    uint8_t flags;        /* bit 0: AC connected */
    uint8_t warningLevel; /* e.g. 0x20 */
    uint8_t reserved;     /* 0 */
    uint8_t batteryLevel; /* 0..255 (0xFF = 100%) */
} CMBatteryInfo;

/* Script Manager variable selectors (GetScriptManagerVariable / SetScriptManagerVariable) */
enum {
    cm_smVersion      = 0,  /* returns 0x0755 (System 7.5.5) */
    cm_smMunged       = 2,
    cm_smEnabled      = 4,
    cm_smBidirect     = 6,
    cm_smFontForce    = 8,
    cm_smIntlForce    = 10,
    cm_smForced       = 12,
    cm_smDefault      = 14,
    cm_smSysScript    = 18,
    cm_smLastScript   = 20,
    cm_smKeyScript    = 22,
    cm_smSysRef       = 24,
    cm_smCharPortion  = 34,
    cm_smDoubleByte   = 36,
    cm_smRegionCode   = 40
};

/* Script variable selectors (GetScriptVariable) */
enum {
    cm_smScriptVersion       = 0,
    cm_smScriptMunged        = 2,
    cm_smScriptEnabled       = 4,
    cm_smScriptRight         = 6,
    cm_smScriptJust          = 8,
    cm_smScriptRedraw        = 10,
    cm_smScriptSysFond       = 12,
    cm_smScriptAppFond       = 14,
    cm_smScriptLang          = 28,
    cm_smScriptMonoFondSize  = 78,
    cm_smScriptSmallFondSize = 82,
    cm_smScriptSysFondSize   = 84,
    cm_smScriptAppFondSize   = 86,
    cm_smScriptHelpFondSize  = 88,
    cm_smScriptValidStyles   = 90,
    cm_smScriptAliasStyle    = 92
};

/* CharacterType masks */
enum {
    cm_smCharPunct   = 0x0000,
    cm_smCharAscii   = 0x0001,
    cm_smCharEuro    = 0x0007,
    cm_smPunctNumber = 0x0100,
    cm_smPunctSymbol = 0x0200,
    cm_smPunctBlank  = 0x0300,
    cm_smCharLower   = 0x0000,
    cm_smCharUpper   = 0x2000
};

/* StyledLineBreak return codes */
enum {
    cm_smBreakWord     = 0,
    cm_smBreakChar     = 1,
    cm_smBreakOverflow = 2
};

/* Standard InterfaceLib error codes */
enum {
    cm_noErr    = 0,
    cm_fnfErr   = -43,
    cm_paramErr = -50,
    cm_badUnit  = -21
};

/* Classic QuickDraw 8-color constants (ForeColor / BackColor) */
enum {
    cm_blackColor   = 33,
    cm_whiteColor   = 30,
    cm_redColor     = 205,
    cm_greenColor   = 341,
    cm_blueColor    = 409,
    cm_cyanColor    = 273,
    cm_magentaColor = 137,
    cm_yellowColor  = 69
};

/* Event mask & event types (WaitNextEvent) */
enum {
    cm_nullEvent   = 0,
    cm_mouseDown   = 1,
    cm_keyDown     = 3,
    cm_everyEvent  = 0xFFFF
};

typedef struct CMEventRecord {
    uint16_t what;
    uint32_t message;
    uint32_t when;
    CMPoint  where;
    uint16_t modifiers;
} CMEventRecord;

/* Function-pointer dispatch table for freestanding C++ PowerPC GUI apps (TVector/CFM ABI).
 * A loader or CFM startup shim populates these slots with InterfaceLib function pointers.
 */
typedef struct CMToolboxTable {
    void     (*InitGraf)(void* globalPtr);
    void     (*InitFonts)(void);
    void     (*InitWindows)(void);
    void     (*InitMenus)(void);
    void     (*TEInit)(void);
    void     (*InitDialogs)(void* resumeProc);
    void     (*InitCursor)(void);
    void*    (*NewCWindow)(void* wStorage, const CMRect* bounds, const uint8_t* title,
                           uint8_t visible, int16_t procID, void* behind,
                           uint8_t goAwayFlag, uint32_t refCon);
    void     (*SetPort)(void* port);
    void     (*SetRect)(CMRect* r, int16_t left, int16_t top, int16_t right, int16_t bottom);
    void     (*EraseRect)(const CMRect* r);
    void     (*ForeColor)(int32_t color);
    void     (*RGBForeColor)(const CMRGBColor* color);
    void     (*PaintRect)(const CMRect* r);
    void     (*PaintOval)(const CMRect* r);
    void     (*MoveTo)(int16_t h, int16_t v);
    void     (*DrawString)(const uint8_t* pstr);
    uint8_t  (*WaitNextEvent)(uint16_t eventMask, CMEventRecord* theEvent, uint32_t sleep, void* mouseRgn);
    void     (*ExitToShell)(void);
} CMToolboxTable;

/* Common PowerPC Mac OS 7.5.5 CFM entrypoints (declared for external PPC apps) */
#if defined(__powerpc__) || defined(__PPC__)
extern void    InitGraf(void* globalPtr);
extern void    InitFonts(void);
extern void    InitWindows(void);
extern void    InitMenus(void);
extern void    TEInit(void);
extern void    InitDialogs(void* resumeProc);
extern void    InitCursor(void);
extern void*   NewCWindow(void* wStorage, const CMRect* bounds, const uint8_t* title,
                          uint8_t visible, int16_t procID, void* behind,
                          uint8_t goAwayFlag, uint32_t refCon);
extern void    SetPort(void* port);
extern void    SetRect(CMRect* r, int16_t left, int16_t top, int16_t right, int16_t bottom);
extern void    EraseRect(const CMRect* r);
extern void    ForeColor(int32_t color);
extern void    RGBForeColor(const CMRGBColor* color);
extern void    PaintRect(const CMRect* r);
extern void    PaintOval(const CMRect* r);
extern void    MoveTo(int16_t h, int16_t v);
extern void    DrawString(const uint8_t* pstr);
extern uint8_t WaitNextEvent(uint16_t eventMask, CMEventRecord* theEvent, uint32_t sleep, void* mouseRgn);

extern long    GetScriptManagerVariable(short selector);
extern short   SetScriptManagerVariable(short selector, long param);
extern long    GetScriptVariable(short script, short selector);
extern short   CharacterByteType(const char* textBuf, short textOffset, short script);
extern short   CharacterType(const char* textBuf, short textOffset, short script);
extern void    FindWordBreaks(const char* textPtr, short textLength, short offset,
                              unsigned char leadingEdge, const void* breaks,
                              CMOffsetPair offsets[3], short script);
extern uint8_t StyledLineBreak(const char* textPtr, long textLen, long textStart,
                               long textEnd, long flags, int32_t* textWidth, long* textOffset);
extern void    LowercaseText(char* textPtr, long len, short script);
extern void    UppercaseText(char* textPtr, long len, short script);
extern void    StripDiacritics(char* textPtr, long len, short script);

extern uint32_t Color2Index(const CMRGBColor* myColor);
extern void     Index2Color(uint32_t index, CMRGBColor* aColor);
extern void     InvertColor(CMRGBColor* myColor);
extern uint8_t  RealColor(const CMRGBColor* color);
extern void     GetSubTable(void* myColors, short iTabRes, void* targetTbl);
extern void     MakeITable(void* cTabH, void* iTabH, short res);
extern void     CTab2Palette(void* cTabH, void* palH, short srcUsage, short srcTolerance);
extern void     Palette2CTab(void* palH, void* cTabH);

extern short   BatteryStatus(uint8_t* status, uint8_t* power);
extern short   ModemStatus(uint8_t* status);
extern short   GetBatteryInfo(short whichBattery, CMBatteryInfo* theInfo);
extern short   CurrentProcessorSpeed(void);
extern short   MaximumProcessorSpeed(void);
extern short   NumBatteriesInstalled(void);
extern void    ExitToShell(void);
#endif

static inline CMRect cmMakeRect(int16_t top, int16_t left, int16_t bottom, int16_t right) {
    CMRect r;
    r.top = top;
    r.left = left;
    r.bottom = bottom;
    r.right = right;
    return r;
}

static inline CMRect cmCenterRect(int16_t winW, int16_t winH, int16_t screenW, int16_t screenH) {
    const int16_t mbarH = 20;
    int16_t left = (int16_t)((screenW - winW) / 2);
    int16_t availH = (int16_t)(screenH - mbarH);
    int16_t top = (int16_t)(mbarH + ((availH - winH) / 2 > 18 ? (availH - winH) / 2 : 18));
    if (top + winH > screenH) top = (int16_t)(screenH > winH + mbarH ? screenH - winH : mbarH);
    return cmMakeRect(top, left, (int16_t)(top + winH), (int16_t)(left + winW));
}

#ifdef __cplusplus
}
#endif

#endif /* CLASSICMAC_PPC_SDK_H */
