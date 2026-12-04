#pragma once
#include "DGKBase.h"

// display mode. The screen resolution (dbScreenWidth / dbScreenHeight) is what programs draw on;
// the window shows it scaled, so dbSetWindowSize does not change the resolution.
void dbSetDisplayMode(int iWidth, int iHeight, int iDepth);
void dbSetDisplayMode(int iWidth, int iHeight, int iDepth, int iVSync);
void dbSetDisplayMode(int iWidth, int iHeight, int iDepth, int iVSync, int iMultisampling, int iMultimonitorMode);
void dbSetDisplayMode(int iWidth, int iHeight, int iDepth, int iVSync, int iMultisampling, int iMultimonitorMode, int iBackbufferWidth, int iBackbufferHeight);
void dbSetDisplayMode(int iWidth, int iHeight, int iDepth, int iVSync, int iMultisampling, int iMultimonitorMode, int iBackbufferWidth, int iBackbufferHeight, int iVRMode);
bool dbSetDisplayModeEx(int iWidth, int iHeight, int iDepth = 32, int iMode = 0, int iVertexProcessing = 0, int iLockable = 0);
bool dbSetDisplayModeVSync(int iWidth, int iHeight, int iDepth, int iVSync);
bool dbSetDisplayModeAntialias(int iWidth, int iHeight, int iDepth, int iVSync, int iMultisampling, int iMultimonitorMode);
void dbRestoreDisplayMode(void);
int dbCheckDisplayMode(int iWidth, int iHeight, int iDepth);
int dbCheckDisplayMode(int iWidth, int iHeight, int iDepth, int iVSync, int iMultisampling, int iMultimonitorMode);
void dbPerformChecklistForDisplayModes(void);
void dbPerformChecklistForGraphicsCards(void);
inline void dbPerformCheckListForDisplayModes(void) { dbPerformChecklistForDisplayModes(); }
inline void dbPerformCheckListForGraphicsCards(void) { dbPerformChecklistForGraphicsCards(); }
void dbSetGraphicsCard(const char* szName);
void dbForceAdapterOrdinal(int iAdapter);
void dbSetGamma(int iRed, int iGreen, int iBlue);
void dbSetEmulationOn(void);
void dbSetEmulationOff(void);
int dbEmulationMode(void);
void dbSetNVPerfHUD(int iUse);
void dbClear(int iRed, int iGreen, int iBlue);

// window
void dbShowWindow(void);
void dbHideWindow(void);
void dbMaximizeWindow(void);
void dbMinimizeWindow(void);
inline void dbMaximiseWindow(void) { dbMaximizeWindow(); }
inline void dbMinimiseWindow(void) { dbMinimizeWindow(); }
void dbRestoreWindow(void);
void dbSetWindowOn(void);              // windowed
void dbSetWindowOff(void);             // full screen
void dbSetWindowSize(int iWidth, int iHeight);
void dbSetWindowPosition(int iX, int iY);
void dbSetWindowTitle(const char* szTitle);
void dbSetWindowLayout(int iStyle, int iCaption, int iIcon); // style or caption 0: no border / title bar
int dbWindowExist(const char* szTitle);
void dbWindowToBack(void);
void dbWindowToFront(void);
void dbWindowToBack(const char* szTitle);
void dbWindowToFront(const char* szTitle);
int dbWindowWidth(void);
int dbWindowHeight(void);
int dbDesktopWidth(void);
int dbDesktopHeight(void);
int dbGetChildWindowWidth(void);
int dbGetChildWindowHeight(void);
int dbGetChildWindowWidth(int iMode);
int dbGetChildWindowHeight(int iMode);
int dbGetChildWindowX(void);
int dbGetChildWindowY(void);
void dbSetChildWindowTruePixel(int iMode);

// direct access to the screen pixels (32-bit, bytes R, G, B, A), uploaded by dbUnlockBackbuffer
void dbLockBackbuffer(void);
void dbUnlockBackbuffer(void);
uintptr_t dbGetBackbufferPtr(void);
int dbGetBackbufferWidth(void);
int dbGetBackbufferHeight(void);
int dbGetBackbufferDepth(void);
int dbGetBackbufferPitch(void);
inline void dbLockBackBuffer(void) { dbLockBackbuffer(); }
inline void dbUnlockBackBuffer(void) { dbUnlockBackbuffer(); }
inline uintptr_t dbGetBackBufferPtr(void) { return dbGetBackbufferPtr(); }
inline int dbGetBackBufferWidth(void) { return dbGetBackbufferWidth(); }
inline int dbGetBackBufferHeight(void) { return dbGetBackbufferHeight(); }
inline int dbGetBackBufferDepth(void) { return dbGetBackbufferDepth(); }
inline int dbGetBackBufferPitch(void) { return dbGetBackbufferPitch(); }

// screen effects / stereo devices (not supported)
void dbTextureScreen(int iImage);
void dbTextureScreen(int iStage, int iImage);
void dbSetScreenEffect(int iEffect);
float dbGetTrackingYaw(int iFiltering);
float dbGetTrackingPitch(int iFiltering);
float dbGetTrackingRoll(int iFiltering);
void dbResetTracking(void);
int dbResetLeftEye(void);

// information
int dbScreenType(void);
int dbScreenWidth(void);
int dbScreenHeight(void);
int dbScreenDepth(void);
int dbScreenInvalid(void);
int dbScreenFPS(void);
char* dbCurrentGraphicsCard(void);
char* dbDirectXVersion(void);
char* dbDirectXRefreshRate(void);
inline char* dbCurrentGraphicsCard$(void) { return dbCurrentGraphicsCard(); }
inline char* dbDirectXVersion$(void) { return dbDirectXVersion(); }
inline char* dbDirectXRefreshRate$(void) { return dbDirectXRefreshRate(); }
