#pragma once
#include "DGKBase.h"

// screen refresh
void dbSyncOn(void);
void dbSyncOff(void);
void dbSync(void);
void dbSyncRate(int rate);
void dbFastSync(void);
void dbFastsync(void); // old spelling, kept for existing code
void dbCLS(void);
void dbCLS(unsigned int dwColor);
void dbDrawToBack(void);
void dbDrawToFront(void);
void dbDrawSpritesFirst(void);
void dbDrawSpritesLast(void);

// print / colour
void dbSetCursor(int x, int y);
void dbPrint(const std::string& text);
void dbPrint(int value);
void dbPrint(float value);
void dbPrint(void);
void dbInput(const std::string& text, int variable);
unsigned int dbRGB(int iRed, int iGreen, int iBlue);
int dbRGBR(unsigned int dwColor);
int dbRGBG(unsigned int dwColor);
int dbRGBB(unsigned int dwColor);
void dbInk(unsigned int dwForeground, unsigned int dwBackground);

// timing
void dbWait(int ms);
void dbSleep(int ms);
void dbWaitKey(void);
void dbWaitMouse(void);
void dbSuspendForKey(void);
void dbSuspendForMouse(void);
int dbTimer(void);

// maths (angles are in degrees, like DarkGDK)
void dbRandomize(int seed);
int dbRND(int range);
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
float dbCurveValue(float destination, float current, float speed);
float dbCurveAngle(float destination, float current, float speed);
float dbWrapValue(float angle);
float dbNewXValue(float x, float angle, float step);
float dbNewYValue(float y, float angle, float step);
float dbNewZValue(float z, float angle, float step);

// system strings
char* dbInKey$(void);
char* dbCL$(void);
char* dbGetDate$(void);
char* dbGetTime$(void);
