#pragma once
// DarkGDK matrices: grid landscapes of textured tiles (DarkBASIC Pro's CMatrixC.cpp).
// Heights, normals and tiles are stored per grid point and only reach the visible
// mesh with dbUpdateMatrix, as in DBPro (dbPrepareMatrixTexture also updates).

void dbMakeMatrix(int iID, float fWidth, float fDepth, int iXSegmented, int iZSegmented);
void dbDeleteMatrix(int iID);
void dbFillMatrix(int iID, float fHeight, int iTile);
void dbRandomizeMatrix(int iID, int iHeight);
void dbUpdateMatrix(int iID);

void dbSetMatrixWireframeOn(int iID);
void dbSetMatrixWireframeOff(int iID);
void dbGhostMatrixOn(int iID);
void dbGhostMatrixOn(int iID, int iMode);
void dbGhostMatrixOff(int iID);
void dbSetMatrix(int iID, int bWireframe, int bTransparency, int bCull, int iFilter, int bLight, int bFog, int bAmbient);
void dbSetMatrixTexture(int iID, int iTextureMode, int iMipGen);
void dbSetMatrixTrim(int iID, float fTrimX, float fTrimY);
void dbSetMatrixPriority(int iID, int iPriority);

void dbPositionMatrix(int iID, float fX, float fY, float fZ);
void dbPositionMatrix(int iID, int iVector);
void dbSetVector3ToMatrixPosition(int iVector, int iID);

void dbPrepareMatrixTexture(int iID, int iImage, int iAcross, int iDown);
void dbSetMatrixHeight(int iID, int iX, int iZ, float fHeight);
void dbSetMatrixNormal(int iID, int iX, int iZ, float fX, float fY, float fZ);
void dbSetMatrixTile(int iID, int iX, int iZ, int iTile);

void dbShiftMatrixUp(int iID);
void dbShiftMatrixDown(int iID);
void dbShiftMatrixLeft(int iID);
void dbShiftMatrixRight(int iID);

float dbGetGroundHeight(int iID, float fX, float fZ);
float dbGetMatrixHeight(int iID, int iX, int iZ);
int dbMatrixExist(int iID);
float dbMatrixPositionX(int iID);
float dbMatrixPositionY(int iID);
float dbMatrixPositionZ(int iID);
int dbMatrixTileCount(int iID);
int dbMatrixTilesExist(int iID);
int dbMatrixWireframeState(int iID);
