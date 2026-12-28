#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "quickdraw.h"

namespace mac {
namespace toolbox_ui {

// =========================================================================
// Classic Mac OS Toolbox UI Emulation (Control Manager + TextEdit)
// =========================================================================
// Mirrors Apple's Inside Macintosh Control Manager & TextEdit APIs
// (NewControl, SetControlValue, TestControl, Draw1Control, TENew, TEKey,
// TEClick, TEUpdate, ...). The ControlRecord / TERec fields match the real
// Toolbox records, so UI code written against this API ports directly:
//
//   - Linux / Windows / ClassicMac: everything is drawn by this emulation
//     into the software QuickDraw framebuffer.
//   - Real PowerPC Mac OS: page content (including HTML form controls) is
//     still drawn by this emulation into an offscreen buffer, while browser
//     chrome is turned into *real* Control Manager / TextEdit objects by
//     ppc-macos/native_toolbox_bridge.cpp, using the same records.

// Standard Mac OS Control Definition Procedure IDs (CDEF procIDs)
enum ControlProcID : int16_t {
    pushButProc   = 0,  // Standard rounded push button
    checkBoxProc  = 1,  // Standard checkbox
    radioButProc  = 2,  // Standard radio button
    popupMenuProc = 16  // Classic Mac popup menu (<select>)
};

// Standard Mac OS Control Part Codes
enum ControlPartCode : int16_t {
    kControlNoPart       = 0,
    kControlButtonPart   = 10,
    kControlCheckBoxPart = 11,
    kControlRadioPart    = 11,
    kControlPopupPart    = 12
};

// Control Manager ControlRecord emulation
struct ControlRecord {
    MacRect bounds{0, 0, 0, 0};
    std::string title;
    bool visible = true;
    int16_t value = 0;        // 0 = unchecked/off, 1 = checked/on, or selected index
    int16_t minValue = 0;
    int16_t maxValue = 1;
    int16_t procID = pushButProc;
    uint8_t hiliteState = 0;  // 0 = normal, 1..253 = pressed part, 255 = disabled
    bool isDefault = false;   // Mac OS 7.5 default push button double-ring
    int32_t refCon = 0;
};

using ControlRef = std::shared_ptr<ControlRecord>;

// TextEdit TERec emulation (compatible with single-line & multi-line fields)
struct TERec {
    MacRect destRect{0, 0, 0, 0};
    MacRect viewRect{0, 0, 0, 0};
    int16_t txFont = FONT_GENEVA;
    uint8_t txFace = STYLE_PLAIN;
    std::string text;
    size_t selStart = 0;
    size_t selEnd = 0;
    size_t selAnchor = 0;
    int scrollX = 0;
    bool active = false;
    bool multiline = false;
    bool passwordMode = false;
    bool enabled = true;
};

using TERef = std::shared_ptr<TERec>;

// --- Control Manager API (Inside Macintosh: Controls.h equivalents) ---

ControlRef NewControl(const MacRect& bounds,
                      const std::string& title,
                      bool visible,
                      int16_t value,
                      int16_t minVal,
                      int16_t maxVal,
                      int16_t procID,
                      int32_t refCon = 0);

void DisposeControl(ControlRef& ctrl);
void SetControlTitle(const ControlRef& ctrl, const std::string& title);
std::string GetControlTitle(const ControlRef& ctrl);
void SetControlValue(const ControlRef& ctrl, int16_t val);
int16_t GetControlValue(const ControlRef& ctrl);
void HiliteControl(const ControlRef& ctrl, uint8_t hiliteState);
void MoveControl(const ControlRef& ctrl, int16_t h, int16_t v);
void SizeControl(const ControlRef& ctrl, int16_t w, int16_t h);
ControlPartCode TestControl(const ControlRef& ctrl, int16_t h, int16_t v);

void Draw1Control(QuickDraw& qd, const ControlRef& ctrl);

// --- TextEdit API (Inside Macintosh: TextEdit.h equivalents) ---

TERef TENew(const MacRect& destRect, const MacRect& viewRect,
            bool multiline = false, bool passwordMode = false);
void TEDispose(TERef& te);
void TESetText(const TERef& te, const std::string& text);
std::string TEGetText(const TERef& te);
void TEActivate(const TERef& te);
void TEDeactivate(const TERef& te);
void TESetSelect(const TERef& te, size_t selStart, size_t selEnd);
bool TEKey(const TERef& te, uint8_t ch, bool shift = false);
size_t TEHitTest(const TERef& te, int16_t localH, int16_t localV);
size_t TEClick(const TERef& te, int16_t localH, int16_t localV, bool extendSelection = false);
size_t TEDragSelect(const TERef& te, int16_t localH, int16_t localV);
void TEDoubleClick(const TERef& te, int16_t localH, int16_t localV);
std::string TEGetSelectedText(const TERef& te);
std::string TECopy(const TERef& te);
std::string TECut(const TERef& te);
bool TEPaste(const TERef& te, const std::string& text);

void TEUpdate(QuickDraw& qd, const TERef& te, const std::string& placeholder = {});

} // namespace toolbox_ui
} // namespace mac
