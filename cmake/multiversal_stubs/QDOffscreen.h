/* Clean-room MIT Multiversal-compatible stub header. */
#pragma once
#include "Quickdraw.h"

extern "C" {
OSErr NewGWorld(GWorldPtr* offscreenGWorld, int16_t pixelDepth,
                const Rect* boundsRect, Handle cTable,
                Handle aGDevice, uint32_t flags);
void DisposeGWorld(GWorldPtr offscreenGWorld);
PixMapHandle GetGWorldPixMap(GWorldPtr offscreenGWorld);
Boolean LockPixels(PixMapHandle pm);
void UnlockPixels(PixMapHandle pm);
Ptr GetPixBaseAddr(PixMapHandle pm);
void SetGWorld(CGrafPtr port, Handle gdh);
void GetGWorld(CGrafPtr* port, Handle* gdh);
}
