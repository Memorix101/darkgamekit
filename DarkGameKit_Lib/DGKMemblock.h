#pragma once
#include "DGKBase.h"

void dbMakeMemblock(int iMemblock, int iSize);
void dbDeleteMemblock(int iMemblock);
int dbMemblockExist(int iMemblock);
uintptr_t dbGetMemblockPtr(int iMemblock);
int dbGetMemblockSize(int iMemblock);
void dbCopyMemblock(int iFrom, int iTo, int iFromPos, int iToPos, int iBytes);

void dbWriteMemblockByte(int iMemblock, int iPos, int iByte);
void dbWriteMemblockWord(int iMemblock, int iPos, int iWord);
void dbWriteMemblockDWORD(int iMemblock, int iPos, unsigned int dwValue);
void dbWriteMemblockFloat(int iMemblock, int iPos, float fValue);
int dbMemblockByte(int iMemblock, int iPos);
int dbMemblockWord(int iMemblock, int iPos);
unsigned int dbMemblockDWORD(int iMemblock, int iPos);
float dbMemblockFloat(int iMemblock, int iPos);
inline void dbWriteMemblockDword(int iMemblock, int iPos, unsigned int dwValue) { dbWriteMemblockDWORD(iMemblock, iPos, dwValue); }
inline unsigned int dbMemblockDword(int iMemblock, int iPos) { return dbMemblockDWORD(iMemblock, iPos); }

// Image / bitmap layout: width, height, depth (32) as DWORDs, then pixels as bytes B, G, R, A
void dbMakeMemblockFromImage(int iMemblock, int iImage);
void dbMakeImageFromMemblock(int iImage, int iMemblock);
void dbMakeMemblockFromBitmap(int iMemblock, int iBitmap);
void dbMakeBitmapFromMemblock(int iBitmap, int iMemblock);
// Sound layout: WAVEFORMATEX fields as DWORDs (format tag, channels, samples per second,
// bytes per second, block align, bits per sample, extra size), then the PCM samples
void dbMakeMemblockFromSound(int iMemblock, int iSound);
void dbMakeSoundFromMemblock(int iSound, int iMemblock);
// meshes are part of the 3D modules
void dbMakeMemblockFromMesh(int iMemblock, int iMesh);
void dbMakeMeshFromMemblock(int iMesh, int iMemblock);
void dbChangeMeshFromMemblock(int iMesh, int iMemblock);

// access for plugins
unsigned char* dbExtMakeMemblock(int iMemblock, unsigned int dwSize);
void dbExtFreeMemblock(int iMemblock);
unsigned int dbExtGetMemblockSize(int iMemblock);
void dbExtSetMemblockSize(int iMemblock, unsigned int dwSize);
unsigned char* dbExtGetMemblockPtr(int iMemblock);
