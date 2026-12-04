#pragma once
#include "DGKBase.h"

// keyboard
int dbKeyState(int iScanCode);         // DirectInput scan code (DIK_*), as in DarkGDK
int dbScanCode(void);
int dbGetKeyState(int iVirtualKey);    // Windows virtual key code (VK_*)
void dbSetKeyStateToggle(int iVirtualKey, int iFlag);
int dbUpKey(void);
int dbDownKey(void);
int dbLeftKey(void);
int dbRightKey(void);
int dbControlKey(void);
int dbShiftKey(void);
int dbSpaceKey(void);
int dbReturnKey(void);
int dbEscapeKey(void);
void dbDisableEscapeKey(void);         // by default Escape closes the program (LoopGDK returns false)
void dbEnableEscapeKey(void);
inline void dbDisableEscapekey(void) { dbDisableEscapeKey(); }
inline void dbEnableEscapekey(void) { dbEnableEscapeKey(); }
void dbDisableSystemKeys(void);
void dbEnableSystemKeys(void);

// typed text
char* dbInKey(void);                   // the character of the key held down, or ""
char* dbEntry(void);                   // everything typed since dbClearEntryBuffer
char* dbEntry(int iAutoBackspace);     // 1: backspace removes characters instead of being stored as "\b"
inline char* dbGetEntry(void) { return dbEntry(); }
inline char* dbGetEntry(int iAutoBackspace) { return dbEntry(iAutoBackspace); }
inline char* dbEntry$(void) { return dbEntry(); }
inline char* dbEntry$(int iAutoBackspace) { return dbEntry(iAutoBackspace); }
void dbClearEntryBuffer(void);
inline void dbClearDataInput(void) { dbClearEntryBuffer(); }

// clipboard / registry
void dbWriteToClipboard(const char* szText);
char* dbGetClipboard(void);
inline char* dbGetClipboard$(void) { return dbGetClipboard(); }
void dbSetRegistryHKey(int iCurrentUserMode); // 1 (default): HKEY_CURRENT_USER, 0: HKEY_LOCAL_MACHINE
void dbWriteToRegistry(const char* szFolder, const char* szKey, int iValue);
int dbGetRegistry(const char* szFolder, const char* szKey);
void dbWriteStringToRegistry(const char* szFolder, const char* szKey, const char* szValue);
void dbWriteStringToRegistry(const char* szFolder, const char* szKey, const char* szValue, int iCurrentUserMode);
char* dbGetRegistryString(const char* szFolder, const char* szKey);
char* dbGetRegistryString(const char* szFolder, const char* szKey, int iCurrentUserMode);
inline void dbWriteToRegistryS(const char* szFolder, const char* szKey, const char* szValue) { dbWriteStringToRegistry(szFolder, szKey, szValue); }
inline char* dbGetRegistryS(const char* szFolder, const char* szKey) { return dbGetRegistryString(szFolder, szKey); }
inline char* dbGetRegistry$(const char* szFolder, const char* szKey) { return dbGetRegistryString(szFolder, szKey); }

// mouse (coordinates in screen pixels)
int dbMouseX(void);
int dbMouseY(void);
int dbMouseZ(void);                    // wheel position, 120 per notch
int dbMouseClick(void);                // 1 left, 2 right, 4 middle, 8 / 16 extra buttons
int dbMouseMoveX(void);
int dbMouseMoveY(void);
int dbMouseMoveZ(void);
void dbPositionMouse(int iX, int iY);
void dbHideMouse(void);
void dbShowMouse(void);
void dbChangeMouse(int iCursor);       // raylib cursor shape: 0 default, 1 arrow, 2 I-beam, 3 crosshair, 4 hand ...
void dbChangeMouse(int iCursor, int iTouchFriendly);

// joystick: the current control device (first gamepad by default). Axes range from -1000 to 1000.
int dbJoystickUp(void);
int dbJoystickDown(void);
int dbJoystickLeft(void);
int dbJoystickRight(void);
int dbJoystickX(void);
int dbJoystickY(void);
int dbJoystickZ(void);
int dbJoystickFireA(void);
int dbJoystickFireB(void);
int dbJoystickFireC(void);
int dbJoystickFireD(void);
int dbJoystickFireX(int iButton);
inline int dbJoystickFireXL(int iButton) { return dbJoystickFireX(iButton); }
int dbJoystickSliderA(void);
int dbJoystickSliderB(void);
int dbJoystickSliderC(void);
int dbJoystickSliderD(void);
int dbJoystickTwistX(void);
int dbJoystickTwistY(void);
int dbJoystickTwistZ(void);
int dbJoystickHatAngle(int iHat);      // hundredths of a degree, -1 when centred
int dbJoystickInformation(int iInfo);
void dbSetJoystickDeadzone(int iPercentage);

// force feedback (gamepad rumble). Magnitudes 0-100, durations in milliseconds.
void dbForceUp(int iMagnitude);
void dbForceDown(int iMagnitude);
void dbForceLeft(int iMagnitude);
void dbForceRight(int iMagnitude);
void dbForceAngle(int iMagnitude, int iAngle, int iDuration);
void dbForceNoEffect(void);
void dbForceWaterEffect(int iMagnitude, int iDuration);
void dbForceShoot(int iMagnitude, int iDuration);
void dbForceChainsaw(int iMagnitude, int iDuration);
void dbForceImpact(int iMagnitude, int iDuration);
void dbForceAutoCenterOn(void);
void dbForceAutoCenterOff(void);

// control devices (gamepads)
void dbPerformChecklistControlDevices(void);
inline void dbPerformChecklistForControlDevices(void) { dbPerformChecklistControlDevices(); }
void dbSetControlDevice(const char* szName);
void dbSetControlDevice(const char* szName, int iIndex);
void dbSetControlDeviceIndex(int iIndex);
int dbControlDeviceIndex(void);
char* dbGetControlDevice(void);
inline char* dbControlDeviceName(void) { return dbGetControlDevice(); }
inline char* dbControlDeviceName$(void) { return dbGetControlDevice(); }
int dbControlDeviceX(void);
int dbControlDeviceY(void);
int dbControlDeviceZ(void);
