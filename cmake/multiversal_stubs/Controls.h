/* Clean-room MIT Multiversal-compatible stub header. */
#pragma once
#include "Windows.h"

enum { pushButProc = 0, checkBoxProc = 1, radioButProc = 2, scrollBarProc = 16 };
enum { kControlIndicatorPart = 129, kControlUpButtonPart = 20, kControlDownButtonPart = 21,
       kControlPageUpPart = 22, kControlPageDownPart = 23 };

extern "C" {
ControlRef NewControl(WindowRef owningWindow, const Rect* boundsRect,
                      ConstStr255Param controlTitle, Boolean visible,
                      int16_t value, int16_t min, int16_t max,
                      int16_t procID, int32_t refCon);
void DisposeControl(ControlRef theControl);
void DrawControls(WindowRef theWindow);
int16_t FindControl(Point testPoint, WindowRef theWindow, ControlRef* theControl);
int16_t TrackControl(ControlRef theControl, Point startPoint, void* actionProc);
int16_t GetControlValue(ControlRef theControl);
void SetControlValue(ControlRef theControl, int16_t newValue);
void SetControlMinimum(ControlRef theControl, int16_t newMin);
void SetControlMaximum(ControlRef theControl, int16_t newMax);
void MoveControl(ControlRef theControl, int16_t h, int16_t v);
void SizeControl(ControlRef theControl, int16_t w, int16_t h);
void HiliteControl(ControlRef theControl, int16_t hiliteState);
}
