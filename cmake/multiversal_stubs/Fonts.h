/* Clean-room MIT Multiversal-compatible stub header. */
#pragma once
#include "Types.h"

enum { systemFont = 0, applFont = 1, geneva = 3, monaco = 4, helvetica = 21 };

extern "C" {
void InitFonts(void);
void GetFNum(ConstStr255Param name, int16_t* familyID);
void GetFontName(int16_t familyID, Str255 name);
}
