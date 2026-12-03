#pragma once
#include "DGKBase.h"

// keyboard. Scan codes are DirectInput (DIK_*) codes, as used by DarkGDK.
bool dbKeyState(int iScanCode);
int dbScanCode(void);
bool dbUpKey(void);
bool dbDownKey(void);
bool dbLeftKey(void);
bool dbRightKey(void);
bool dbControlKey(void);
bool dbShiftKey(void);
bool dbSpaceKey(void);
bool dbReturnKey(void);
bool dbEscapeKey(void);
void dbDisableEscapeKey(void);
void dbEnableEscapeKey(void);

// mouse
int dbMouseX(void);
int dbMouseY(void);
int dbMouseZ(void);
int dbMouseClick(void); // 1 left, 2 right, 4 middle (added together)
int dbMouseMoveX(void);
int dbMouseMoveY(void);
int dbMouseMoveZ(void);
void dbPositionMouse(int iX, int iY);
void dbHideMouse(void);
void dbShowMouse(void);
