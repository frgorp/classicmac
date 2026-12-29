/* Clean-room MIT Multiversal-compatible stub header. */
#pragma once
#include "Types.h"

static inline int16_t HiWord(int32_t x) { return static_cast<int16_t>((static_cast<uint32_t>(x) >> 16) & 0xFFFFu); }
static inline int16_t LoWord(int32_t x) { return static_cast<int16_t>(static_cast<uint32_t>(x) & 0xFFFFu); }
static inline void NumToString(int32_t, Str255 s) { if (s) s[0] = 0; }
static inline void StringToNum(ConstStr255Param, int32_t* n) { if (n) *n = 0; }
