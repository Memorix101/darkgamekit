#pragma once
// DarkGDK particles, following DarkBASIC Pro's particle module (Shared/SpecialEffects).
//
// dbMakeParticles emitters are the DirectX "point sprites" sample DBPro is built on:
// particles shoot up from the emitter, fall with gravity, fade, and burst into sparks
// when they hit the floor (y = 0 of the particle system). The system is scaled by its
// radius, and each particle is drawn as a short trail of camera-facing sprites sized like
// Direct3D's scaled point sprites. Snow and fire particles are DBPro's snowstorm effect:
// small quads falling (snow) or rising (fire) inside a box, drawn without depth testing.
// The simulation advances one step per drawn frame, as in DBPro.

void dbMakeParticles(int iID, int iImageIndex, int maxParticles, float fRadius);
void dbMakeSnowParticles(int iID, int iImageIndex, int maxParticles, float fX, float fY, float fZ, float fWidth, float fHeight, float fDepth);
void dbMakeFireParticles(int iID, int iImageIndex, int maxParticles, float fX, float fY, float fZ, float fWidth, float fHeight, float fDepth);
void dbDeleteParticles(int iID);

void dbPositionParticles(int iID, float fX, float fY, float fZ);
void dbPositionParticles(int iID, int iVector);
void dbRotateParticles(int iID, float fX, float fY, float fZ);
void dbRotateParticles(int iID, int iVector);
void dbPositionParticleEmissions(int iID, float fX, float fY, float fZ);
void dbSetVector3ToParticlesPosition(int iVector, int iID);
void dbSetVector3ToParticlesRotation(int iVector, int iID);

void dbColorParticles(int iID, int iRed, int iGreen, int iBlue);
void dbSetParticleEmissions(int iID, int iNumber);
void dbSetParticleSpeed(int iID, float fTime);
void dbSetParticleVelocity(int iID, float fVelocity);
void dbSetParticleGravity(int iID, float fGravity);
void dbSetParticleChaos(int iID, float fChaos);
void dbSetParticleLife(int iID, int iLifeValue);
void dbSetParticleFloor(int iID, int iFlag);
void dbGhostParticlesOn(int iID, int iMode);
void dbGhostParticlesOn(int iID, int iMode, float fPercentage);
void dbGhostParticlesOff(int iID);
void dbHideParticles(int iID);
void dbShowParticles(int iID);

bool dbParticlesExist(int iID);
float dbParticlesPositionX(int iID);
float dbParticlesPositionY(int iID);
float dbParticlesPositionZ(int iID);
