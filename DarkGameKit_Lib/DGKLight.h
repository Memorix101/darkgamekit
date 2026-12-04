#pragma once
// DarkGDK lights, ambient light and fog. Light 0 is a white directional light that exists
// from the start; up to 8 enabled lights take part in lighting, as in Direct3D 9.

void dbMakeLight(int iID);
void dbDeleteLight(int iID);
int dbLightExist(int iID);
void dbShowLight(int iID);
void dbHideLight(int iID);
void dbColorLight(int iID, unsigned int dwColor);
void dbColorLight(int iID, int iR, int iG, int iB);
void dbPositionLight(int iID, float fX, float fY, float fZ);
void dbPositionLight(int iID, int iVector);
void dbRotateLight(int iID, float fX, float fY, float fZ);
void dbRotateLight(int iID, int iVector);
void dbPointLight(int iID, float fX, float fY, float fZ);
void dbSetPointLight(int iID, float fX, float fY, float fZ);
void dbSetSpotLight(int iID, float fInner, float fOuter);
void dbSetDirectionalLight(int iID, float fX, float fY, float fZ);
void dbSetLightRange(int iID, float fRange);
void dbSetLightToObjectOrientation(int iID, int iObjectID);
void dbSetLightToObjectPosition(int iID, int iObjectID);
void dbSetNormalizationOn(void);
void dbSetNormalizationOff(void);

float dbLightPositionX(int iID);
float dbLightPositionY(int iID);
float dbLightPositionZ(int iID);
float dbLightDirectionX(int iID);
float dbLightDirectionY(int iID);
float dbLightDirectionZ(int iID);
float dbLightRange(int iID);
int dbLightType(int iID);       // 1 point, 2 spot, 3 directional
int dbLightVisible(int iID);
void dbSetVector3ToLightPosition(int iVector, int iID);
void dbSetVector3ToLightRotation(int iVector, int iID);

void dbSetAmbientLight(int iPercent);
void dbColorAmbientLight(unsigned int dwColor);
int dbAmbientLight(void);

void dbFogOn(void);
void dbFogOff(void);
void dbFogColor(unsigned int dwColor);
void dbFogColor(int iR, int iG, int iB);
void dbFogDistance(int iDistance);
void dbFogDistance(int iStartDistance, int iFinishDistance);
