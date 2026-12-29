/* Clean-room MIT Multiversal-compatible stub header. */
#pragma once
#include "Types.h"

extern "C" {
Ptr NewPtr(Size byteCount);
Ptr NewPtrClear(Size byteCount);
void DisposePtr(Ptr p);
Handle NewHandle(Size byteCount);
Handle NewHandleClear(Size byteCount);
void DisposeHandle(Handle h);
Size GetHandleSize(Handle h);
void SetHandleSize(Handle h, Size newSize);
void HLock(Handle h);
void HUnlock(Handle h);
void BlockMoveData(const void* srcPtr, void* destPtr, Size byteCount);
}
