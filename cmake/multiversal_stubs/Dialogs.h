/* Clean-room MIT Multiversal-compatible stub header. */
#pragma once
#include "Windows.h"

extern "C" {
void InitDialogs(void* resumeProc);
void ParamText(ConstStr255Param p0, ConstStr255Param p1, ConstStr255Param p2, ConstStr255Param p3);
int16_t Alert(int16_t alertID, void* modalFilter);
int16_t StopAlert(int16_t alertID, void* modalFilter);
int16_t NoteAlert(int16_t alertID, void* modalFilter);
int16_t CautionAlert(int16_t alertID, void* modalFilter);
}
