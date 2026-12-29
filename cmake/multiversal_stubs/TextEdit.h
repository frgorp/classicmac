/* Clean-room MIT Multiversal-compatible stub header. */
#pragma once
#include "Quickdraw.h"

extern "C" {
void TEInit(void);
TEHandle TENew(const Rect* destRect, const Rect* viewRect);
void TEDispose(TEHandle hTE);
void TEActivate(TEHandle hTE);
void TEDeactivate(TEHandle hTE);
void TEIdle(TEHandle hTE);
void TEKey(int16_t key, TEHandle hTE);
void TEClick(Point pt, Boolean extend, TEHandle hTE);
void TECopy(TEHandle hTE);
void TECut(TEHandle hTE);
void TEPaste(TEHandle hTE);
void TESetSelect(int32_t selStart, int32_t selEnd, TEHandle hTE);
void TESetText(const void* text, int32_t length, TEHandle hTE);
Handle TEGetText(TEHandle hTE);
void TEUpdate(const Rect* rUpdate, TEHandle hTE);
}
