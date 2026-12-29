/* Clean-room MIT Multiversal-compatible stub header. */
#pragma once
#include "Quickdraw.h"

struct TPrInfo {
    int16_t iDev;
    int16_t iVRes;
    int16_t iHRes;
    Rect    rPage;
};
struct TPrint {
    int16_t iPrVersion;
    TPrInfo prInfo;
    uint8_t opaque[104];
};
typedef TPrint* TPPrint;
typedef TPPrint* THPrint;
struct TPrStatus {
    int16_t iTotPages;
    int16_t iCurPage;
    uint8_t opaque[22];
};
struct TPrPort {
    GrafPort gPort;
};
typedef TPrPort* TPPrPort;

extern "C" {
void PrOpen(void);
void PrClose(void);
int16_t PrError(void);
void PrintDefault(THPrint hPrint);
Boolean PrValidate(THPrint hPrint);
Boolean PrStlDialog(THPrint hPrint);
Boolean PrJobDialog(THPrint hPrint);
TPPrPort PrOpenDoc(THPrint hPrint, TPPrPort pPrPort, Ptr pIOBuf);
void PrCloseDoc(TPPrPort pPrPort);
void PrOpenPage(TPPrPort pPrPort, Rect* pPageFrame);
void PrClosePage(TPPrPort pPrPort);
void PrPicFile(THPrint hPrint, TPPrPort pPrPort, Ptr pIOBuf, Ptr pDevBuf, TPrStatus* prStatus);
}
