#pragma once
#include "DGKBase.h"

// Bitmap 0 is the screen. Bitmaps 1 and up are off-screen drawing surfaces.
void dbCreateBitmap(int iBitmap, int iWidth, int iHeight);
void dbCreateBitmap(int iBitmap, int iWidth, int iHeight, int iSystemMemoryMode);
void dbLoadBitmap(const char* szFilename, int iBitmap);
void dbLoadBitmap(const char* szFilename);
void dbSaveBitmap(const char* szFilename, int iBitmap);
void dbSaveBitmap(const char* szFilename);
void dbCopyBitmap(int iFrom, int iTo);
void dbCopyBitmap(int iFrom, int iLeft, int iTop, int iRight, int iBottom, int iTo, int iToLeft, int iToTop, int iToRight, int iToBottom);
void dbDeleteBitmap(int iBitmap);
void dbFlipBitmap(int iBitmap);
void dbMirrorBitmap(int iBitmap);
void dbFadeBitmap(int iBitmap, int iFade);
void dbBlurBitmap(int iBitmap, int iBlurLevel);
void dbSetCurrentBitmap(int iBitmap);
void dbSetBitmapFormat(int iFormat);

int dbCurrentBitmap(void);
int dbBitmapExist(int iBitmap);
int dbBitmapWidth(int iBitmap);
int dbBitmapHeight(int iBitmap);
int dbBitmapDepth(int iBitmap);
int dbBitmapMirrored(int iBitmap);
int dbBitmapFlipped(int iBitmap);
int dbBitmapExist(void);
int dbBitmapWidth(void);
int dbBitmapHeight(void);
int dbBitmapDepth(void);
int dbBitmapMirrored(void);
int dbBitmapFlipped(void);
