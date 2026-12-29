/* Clean-room MIT Multiversal-compatible stub header. */
#pragma once
#include "Types.h"

struct FSSpec {
    int16_t vRefNum;
    int32_t parID;
    Str63   name;
};

enum { fsRdPerm = 1, fsWrPerm = 2, fsRdWrPerm = 3 };

extern "C" {
OSErr FSMakeFSSpec(int16_t vRefNum, int32_t dirID, ConstStr255Param fileName, FSSpec* spec);
OSErr FSpCreate(const FSSpec* spec, OSType creator, OSType fileType, ScriptCode scriptTag);
OSErr FSpOpenDF(const FSSpec* spec, int8_t permission, int16_t* refNum);
OSErr FSRead(int16_t refNum, int32_t* count, void* buffPtr);
OSErr FSWrite(int16_t refNum, int32_t* count, const void* buffPtr);
OSErr SetEOF(int16_t refNum, int32_t logEOF);
OSErr FSClose(int16_t refNum);
}
