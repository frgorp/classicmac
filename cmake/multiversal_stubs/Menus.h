/* Clean-room MIT Multiversal-compatible stub header. */
#pragma once
#include "Types.h"

extern "C" {
void InitMenus(void);
MenuRef NewMenu(int16_t menuID, ConstStr255Param menuTitle);
void AppendMenu(MenuRef menu, ConstStr255Param data);
void InsertMenu(MenuRef menu, int16_t beforeID);
void DeleteMenuItem(MenuRef theMenu, int16_t item);
void DrawMenuBar(void);
int32_t MenuSelect(Point startPt);
int32_t MenuKey(int16_t ch);
void HiliteMenu(int16_t menuID);
void CheckItem(MenuRef theMenu, int16_t item, Boolean checked);
void EnableItem(MenuRef theMenu, int16_t item);
void DisableItem(MenuRef theMenu, int16_t item);
}
