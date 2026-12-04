#pragma once
#include "DGKBase.h"

void dbLoadSound(const char* szFilename, int iSound);
void dbLoadSound(const char* szFilename, int iSound, int iFlag);
void dbLoadSound(const char* szFilename, int iSound, int iFlag, int iSilentFail);
void dbLoadSound(const char* szFilename, int iSound, int iFlag, int iSilentFail, int iGlobal);
void dbLoad3DSound(const char* szFilename, int iSound);
void dbLoad3DSound(const char* szFilename, int iSound, int iSilentFail);
void dbLoad3DSound(const char* szFilename, int iSound, int iSilentFail, int iGlobal);
void dbSaveSound(const char* szFilename, int iSound);
void dbDeleteSound(int iSound);
void dbCloneSound(int iDestination, int iSource);

// positions are byte offsets into the sample data, as in DarkGDK
void dbPlaySound(int iSound);
void dbPlaySound(int iSound, int iStartPosition);
void dbLoopSound(int iSound);
void dbLoopSound(int iSound, int iStart);
void dbLoopSound(int iSound, int iStart, int iEnd);
void dbLoopSound(int iSound, int iStart, int iEnd, int iInitialPosition);
void dbStopSound(int iSound);
void dbPauseSound(int iSound);
void dbResumeSound(int iSound);

void dbSetSoundPan(int iSound, int iPan);           // -10000 (left) to 10000 (right)
void dbSetSoundSpeed(int iSound, int iFrequency);   // playback rate in Hz
void dbSetSoundVolume(int iSound, int iVolume);     // 0 to 100
void dbSetSoundVolumeEx(int iSound, int iHundredthsOfDecibel); // -10000 (silent) to 0
void dbRecordSound(int iSound);
void dbRecordSound(int iSound, int iDuration);
void dbStopRecordingSound(void);
void dbSetEAX(int iEffect);

// 3D sound: the volume falls off with distance and the pan follows the listener's direction
void dbPositionSound(int iSound, float fX, float fY, float fZ);
void dbPositionListener(float fX, float fY, float fZ);
void dbRotateListener(float fX, float fY, float fZ);
void dbScaleListener(float fScale);

int dbSoundExist(int iSound);
int dbSoundType(int iSound);                        // 0 normal, 1 3D
int dbSoundPlaying(int iSound);
int dbSoundLooping(int iSound);
int dbSoundPaused(int iSound);
int dbSoundPan(int iSound);
int dbSoundSpeed(int iSound);
int dbSoundVolume(int iSound);
float dbSoundPositionX(int iSound);
float dbSoundPositionY(int iSound);
float dbSoundPositionZ(int iSound);
float dbListenerPositionX(void);
float dbListenerPositionY(void);
float dbListenerPositionZ(void);
float dbListenerAngleX(void);
float dbListenerAngleY(void);
float dbListenerAngleZ(void);
inline float dbGetSoundPositionX(int iSound) { return dbSoundPositionX(iSound); }
inline float dbGetSoundPositionY(int iSound) { return dbSoundPositionY(iSound); }
inline float dbGetSoundPositionZ(int iSound) { return dbSoundPositionZ(iSound); }
