/* Clean-room MIT Multiversal-compatible stub header. */
#pragma once
#include "Types.h"

extern "C" {
int32_t ZeroScrap(void);
int32_t PutScrap(int32_t length, ResType theType, const void* source);
int32_t GetScrap(Handle hDest, ResType theType, int32_t* offset);
}
