/* Clean-room MIT Multiversal-compatible stub header. */
#pragma once
#include "Quickdraw.h"

enum {
    documentProc = 0, dBoxProc = 1, plainDBox = 2, altDBoxProc = 3,
    noGrowDocProc = 4, movableDBoxProc = 5, zoomDocProc = 8
};
enum {
    inDesk = 0, inMenuBar = 1, inSysWindow = 2, inContent = 3,
    inDrag = 4, inGrow = 5, inGoAway = 6, inZoomIn = 7, inZoomOut = 8
};

extern "C" {
void InitWindows(void);
WindowRef NewWindow(void* wStorage, const Rect* boundsRect, ConstStr255Param title,
                    Boolean visible, int16_t procID, WindowRef behind,
                    Boolean goAwayFlag, int32_t refCon);
WindowRef NewCWindow(void* wStorage, const Rect* boundsRect, ConstStr255Param title,
                     Boolean visible, int16_t procID, WindowRef behind,
                     Boolean goAwayFlag, int32_t refCon);
void DisposeWindow(WindowRef theWindow);
void ShowWindow(WindowRef theWindow);
void HideWindow(WindowRef theWindow);
void SelectWindow(WindowRef theWindow);
WindowRef FrontWindow(void);
int16_t FindWindow(Point thePoint, WindowRef* theWindow);
void DragWindow(WindowRef theWindow, Point startPt, const Rect* boundsRect);
int32_t GrowWindow(WindowRef theWindow, Point startPt, const Rect* bBox);
void SizeWindow(WindowRef theWindow, int16_t w, int16_t h, Boolean fUpdate);
void DrawGrowIcon(WindowRef theWindow);
Boolean TrackGoAway(WindowRef theWindow, Point thePt);
void BeginUpdate(WindowRef theWindow);
void EndUpdate(WindowRef theWindow);
void InvalRect(const Rect* badRect);
void ValidRect(const Rect* goodRect);
void SetWTitle(WindowRef theWindow, ConstStr255Param title);
}
