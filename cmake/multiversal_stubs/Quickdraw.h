/* Clean-room MIT Multiversal-compatible stub header. */
#pragma once
#include "Types.h"

extern QDGlobals qd;

enum { srcCopy = 0, srcOr = 1, srcXor = 2, srcBic = 3, ditherCopy = 64 };
enum { normal = 0, bold = 1, italic = 2, underline = 4, outline = 8, shadow = 16 };
enum { blackColor = 33, whiteColor = 30, redColor = 205, greenColor = 341, blueColor = 409 };
enum { arrowCursor = 0, iBeamCursor = 1, crossCursor = 2, plusCursor = 3, watchCursor = 4 };
enum { smSystemScript = -1 };

extern "C" {
void InitGraf(void* globalPtr);
void InitCursor(void);
void SetPort(GrafPtr port);
void GetPort(GrafPtr* port);
void GlobalToLocal(Point* pt);
void LocalToGlobal(Point* pt);
Boolean PtInRect(Point pt, const Rect* r);
void OffsetRect(Rect* r, int16_t dh, int16_t dv);
void InsetRect(Rect* r, int16_t dh, int16_t dv);
void MoveTo(int16_t h, int16_t v);
void LineTo(int16_t h, int16_t v);
void Line(int16_t dh, int16_t dv);
void PenNormal(void);
void PenSize(int16_t width, int16_t height);
void ForeColor(int32_t color);
void BackColor(int32_t color);
void RGBForeColor(const RGBColor* color);
void RGBBackColor(const RGBColor* color);
void FrameRect(const Rect* r);
void PaintRect(const Rect* r);
void EraseRect(const Rect* r);
void InvertRect(const Rect* r);
void FrameRoundRect(const Rect* r, int16_t ovW, int16_t ovH);
void PaintRoundRect(const Rect* r, int16_t ovW, int16_t ovH);
void EraseRoundRect(const Rect* r, int16_t ovW, int16_t ovH);
void FrameOval(const Rect* r);
void PaintOval(const Rect* r);
void TextFont(int16_t font);
void TextFace(Style face);
void TextSize(int16_t size);
void TextMode(int16_t mode);
void DrawString(ConstStr255Param s);
void DrawText(const void* buf, int16_t firstByte, int16_t byteCount);
int16_t StringWidth(ConstStr255Param s);
int16_t TextWidth(const void* buf, int16_t firstByte, int16_t byteCount);
void ClipRect(const Rect* r);
void CopyBits(const BitMap* srcBits, const BitMap* dstBits,
              const Rect* srcRect, const Rect* dstRect,
              int16_t mode, RgnHandle maskRgn);
CursHandle GetCursor(int16_t cursorID);
void SetCursor(const Cursor* crsr);
void GetMouse(Point* mouseLoc);
Boolean StillDown(void);
Boolean Button(void);
void SysBeep(int16_t duration);
}
