#pragma once
#include "DGKBase.h"
#include "DGKBasic2D.h"

// screen refresh
void dbSyncOn(void);
void dbSyncOff(void);
void dbSync(void);
void dbSync(int iProcessMessages);
void dbSyncRate(int rate);
void dbSyncSleep(int iProcessorFriendly);
void dbSyncMask(unsigned int dwCameraMask);
void dbFastSync(void);
void dbFastSync(int iNoDisplayUpdate);
void dbFastsync(void); // old spelling, kept for existing code
void dbDrawToBack(void);
void dbDrawToFront(void);
void dbDrawToCamera(void);
void dbDrawToScreen(void);
void dbDrawSpritesFirst(void);
void dbDrawSpritesLast(void);
void dbAlwaysActiveOn(void);
void dbAlwaysActiveOff(void);

// print (to the current bitmap, scrolling it when the cursor reaches the bottom)
void dbSetCursor(int x, int y);
void dbPrint(const std::string& text);
void dbPrint(const char* text);
void dbPrint(int value);
void dbPrint(long long value);
void dbPrint(float value);
void dbPrint(double value);
void dbPrint(void);
void dbPrintC(const std::string& text); // print without moving to the next line
void dbPrintC(const char* text);
void dbPrintC(int value);
void dbPrintC(long long value);
void dbPrintC(float value);
void dbPrintC(double value);

// input: shows what is typed at the print cursor and waits for Return
char* dbInput(const char* szPrompt = "");
void dbInput(const char* szPrompt, std::string& value);
void dbInput(const char* szPrompt, int& value);
void dbInput(const char* szPrompt, float& value);
void dbInput(const char* szPrompt, double& value);

// timing
void dbWait(int ms);
void dbSleep(int ms);
void dbWaitKey(void);
void dbWaitMouse(void);
void dbSuspendForKey(void);
void dbSuspendForMouse(void);
int dbTimer(void);
long long dbPerfTimer(void);
long long dbPerfFreq(void);

// maths (angles are in degrees, like DarkGDK)
void dbRandomize(int seed);
int dbRND(int range);                 // 0 to range, inclusive
inline int dbRnd(int range) { return dbRND(range); }
float dbCOS(float value);
float dbSIN(float value);
float dbTAN(float value);
float dbACOS(float value);
float dbASIN(float value);
float dbATAN(float value);
float dbATANFULL(float x, float y);
float dbHCOS(float value);
float dbHSIN(float value);
float dbHTAN(float value);
float dbSQRT(float value);
float dbABS(float value);
int dbINT(float value);
float dbEXP(float value);
float dbCeil(float value);
float dbFloor(float value);
inline float dbCos(float v) { return dbCOS(v); }
inline float dbSin(float v) { return dbSIN(v); }
inline float dbTan(float v) { return dbTAN(v); }
inline float dbAcos(float v) { return dbACOS(v); }
inline float dbAsin(float v) { return dbASIN(v); }
inline float dbAtan(float v) { return dbATAN(v); }
inline float dbAtanFull(float x, float y) { return dbATANFULL(x, y); }
inline float dbSqrt(float v) { return dbSQRT(v); }
inline float dbAbs(float v) { return dbABS(v); }
inline int dbInt(float v) { return dbINT(v); }
inline float dbExp(float v) { return dbEXP(v); }
float dbCurveValue(float destination, float current, float speed);
float dbCurveAngle(float destination, float current, float speed);
float dbWrapValue(float angle);
float dbNewXValue(float x, float angle, float step);
float dbNewYValue(float y, float angle, float step);
float dbNewZValue(float z, float angle, float step);
float dbLerp(float a, float b, float t);
float dbSign(float value);
float dbCopySign(float value, float sign);
int dbFloatToIntFast(float value);
unsigned int dbFloatToDWORDFast(float value);
float dbSqrtFast(float value);
float dbInvSqrtFast(float value);
int dbNextPowerOfTwo(int value);
float dbClamp(float value, float low, float high);
float dbClampSNorm(float value);
float dbClampUNorm(float value);
float dbMin(float a, float b);
float dbMax(float a, float b);

// raw memory (addresses are pointer-sized on 64-bit builds)
uintptr_t dbMakeMemory(int iSize);
void dbDeleteMemory(uintptr_t pMemory);
void dbFillMemory(uintptr_t pMemory, int iByte, int iSize);
void dbCopyMemory(uintptr_t pDestination, uintptr_t pSource, int iSize);
uintptr_t dbManageMemory(uintptr_t pMemory, unsigned int dwSize);
int dbTestMemory(int iSize);
void dbMemorySnapshot(int iMode);

// system strings
char* dbInKey(void);
char* dbCL(void);
char* dbGetDate(void);
char* dbGetTime(void);
char* dbGetDXVersion(void);
inline char* dbInKey$(void) { return dbInKey(); }
inline char* dbCL$(void) { return dbCL(); }
inline char* dbGetDate$(void) { return dbGetDate(); }
inline char* dbGetTime$(void) { return dbGetTime(); }
inline char* dbGetDXVersion$(void) { return dbGetDXVersion(); }

// debugging
void dbBreak(void);
void dbBreak(const std::string& text);
void dbFreeString(void);
void dbEncryptFile(const char* szFilename);
void dbEncryptAllFiles(const char* szFilename);
