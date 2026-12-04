#pragma once
#include "DGKBase.h"

// All drawing goes to the current bitmap (dbSetCurrentBitmap); bitmap 0 is the screen.
// Colours are 0xAARRGGBB values as returned by dbRGB.
void dbCLS(void);
void dbCLS(unsigned int dwColor);
void dbInk(unsigned int dwForeground, unsigned int dwBackground);
void dbDot(int iX, int iY);
void dbDot(int iX, int iY, unsigned int dwColor);
void dbBox(int iLeft, int iTop, int iRight, int iBottom);
void dbBox(int iLeft, int iTop, int iRight, int iBottom, unsigned int dwBottomLeft, unsigned int dwTopLeft, unsigned int dwBottomRight, unsigned int dwTopRight);
void dbLine(int iX1, int iY1, int iX2, int iY2);
void dbCircle(int iX, int iY, int iRadius);
void dbEllipse(int iX, int iY, int iXRadius, int iYRadius);
void dbElipse(int iX, int iY, int iXRadius, int iYRadius); // DarkGDK spelling
void dbCopyArea(int iDestX, int iDestY, int iWidth, int iHeight, int iSourceX, int iSourceY);

unsigned int dbRGB(int iRed, int iGreen, int iBlue);
int dbRGBR(unsigned int dwColor);
int dbRGBG(unsigned int dwColor);
int dbRGBB(unsigned int dwColor);
inline unsigned int dbRgb(int iRed, int iGreen, int iBlue) { return dbRGB(iRed, iGreen, iBlue); }
inline int dbRgbR(unsigned int dwColor) { return dbRGBR(dwColor); }
inline int dbRgbG(unsigned int dwColor) { return dbRGBG(dwColor); }
inline int dbRgbB(unsigned int dwColor) { return dbRGBB(dwColor); }

unsigned int dbPoint(int iX, int iY);

// Pixel access. While locked, dbDot / dbPoint work on a CPU copy of the current bitmap and
// dbGetPixelsPointer points at its 32-bit pixels (bytes R, G, B, A); dbUnlockPixels uploads them.
void dbLockPixels(void);
void dbUnlockPixels(void);
inline void dbUnLockPixels(void) { dbUnlockPixels(); }
uintptr_t dbGetPixelsPointer(void);
int dbGetPixelsPitch(void);
