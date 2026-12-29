/* Clean-room MIT Multiversal-compatible stub header for compile verification.
 * Contains zero proprietary Apple code or headers.
 */
#pragma once
#include <cstdint>
#include <cstddef>

typedef unsigned char  Boolean;
typedef unsigned char  Byte;
typedef char           SignedByte;
typedef int16_t        OSErr;
typedef int32_t        OSStatus;
typedef uint32_t       OSType;
typedef uint32_t       ResType;
typedef uint32_t       Size;
typedef char*          Ptr;
typedef Ptr*           Handle;
typedef unsigned char  Str255[256];
typedef unsigned char  Str63[64];
typedef unsigned char  Str31[32];
typedef const unsigned char* ConstStr255Param;
typedef unsigned char* StringPtr;
typedef uint16_t       Style;
typedef int16_t        ScriptCode;
typedef int16_t        LangCode;
typedef uint32_t       UInt32;
typedef int32_t        SInt32;
typedef uint16_t       UInt16;
typedef int16_t        SInt16;
typedef uint8_t        UInt8;
typedef int8_t         SInt8;
typedef int32_t        Fixed;

enum { noErr = 0, paramErr = -50, fnfErr = -43, memFullErr = -108 };
enum { false_ = 0, true_ = 1 };

struct Point { int16_t v; int16_t h; };
struct Rect { int16_t top; int16_t left; int16_t bottom; int16_t right; };
struct RGBColor { uint16_t red; uint16_t green; uint16_t blue; };
struct BitMap { Ptr baseAddr; int16_t rowBytes; Rect bounds; };
struct PixMap {
    Ptr baseAddr; int16_t rowBytes; Rect bounds;
    int16_t pmVersion; int16_t packType; int32_t packSize;
    Fixed hRes; Fixed vRes; int16_t pixelType; int16_t pixelSize;
    int16_t cmpCount; int16_t cmpSize; int32_t planeBytes;
    Handle pmTable; int32_t pmReserved;
};
typedef PixMap* PixMapPtr;
typedef PixMapPtr* PixMapHandle;
typedef Handle RgnHandle;

struct Cursor { uint16_t data[16]; uint16_t mask[16]; Point hotSpot; };
typedef Cursor* CursPtr;
typedef CursPtr* CursHandle;

struct GrafPort {
    int16_t device;
    BitMap  portBits;
    Rect    portRect;
    RgnHandle visRgn;
    RgnHandle clipRgn;
    Point   pnLoc;
    Point   pnSize;
    int16_t pnMode;
    int16_t txFont;
    Style   txFace;
    int16_t txMode;
    int16_t txSize;
    Rect    portBounds;
};
typedef GrafPort* GrafPtr;
typedef GrafPtr CGrafPtr;
typedef GrafPtr WindowPtr;
typedef WindowPtr WindowRef;
typedef WindowPtr DialogPtr;
typedef DialogPtr DialogRef;
typedef Handle MenuHandle;
typedef MenuHandle MenuRef;
typedef Handle ControlHandle;
typedef ControlHandle ControlRef;
typedef CGrafPtr GWorldPtr;

struct QDGlobals {
    char    privates[76];
    int32_t randSeed;
    BitMap  screenBits;
    Cursor  arrow;
    uint8_t dkGray[8];
    uint8_t ltGray[8];
    uint8_t gray[8];
    uint8_t black[8];
    uint8_t white[8];
    GrafPtr thePort;
};

struct EventRecord {
    uint16_t what;
    uint32_t message;
    uint32_t when;
    Point    where;
    uint16_t modifiers;
};

struct TERec {
    Rect    destRect;
    Rect    viewRect;
    Rect    selRect;
    int16_t lineHeight;
    int16_t fontAscent;
    Point   selPoint;
    int16_t selStart;
    int16_t selEnd;
    int16_t active;
    int16_t teLength;
    Handle  hText;
    int16_t txFont;
    Style   txFace;
    int16_t txMode;
    int16_t txSize;
    GrafPtr inPort;
};
typedef TERec* TEPtr;
typedef TEPtr* TEHandle;

static inline void SetRect(Rect* r, int16_t l, int16_t t, int16_t ri, int16_t b) {
    if (r) { r->left = l; r->top = t; r->right = ri; r->bottom = b; }
}
