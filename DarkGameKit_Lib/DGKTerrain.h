#pragma once
// Terrains built from height map images.
//
// DarkGDK terrain objects (dbSetupTerrain ... dbBuildTerrain) share the object numbers of
// Basic3D, so every object command works on them. A height map pixel becomes a grid
// point: x = column * scale x, z = (rows - 1 - row) * scale z (the top of the image is
// the far end), y = grey level (0..255) * scale y. The diffuse texture is stretched over
// the whole terrain, the detail texture is tiled (dbSetTerrainTiling) and blended with
// MODULATE2X. Lighting from dbSetTerrainLight is baked into the vertex colours when the
// terrain is built. The original plugin's level-of-detail system is not reproduced:
// dbUpdateTerrain has nothing to do, the terrain is drawn at full detail in chunks
// (dbSetTerrainSplit chunks per side).
//
// DarkBASIC Pro's older AdvancedMatrix terrains (MAKE TERRAIN, EnhancedMatrix in the DBPro
// sources) use their own numbers: a square height map, one unit per pixel, white is 100
// units high, and a new terrain is positioned at (0, 0, width) so that it covers 0..width.

// DarkGDK terrain objects
void dbSetupTerrain(void);
void dbMakeObjectTerrain(int iID);
void dbSetTerrainHeightMap(int iID, const char* szFile);
void dbSetTerrainScale(int iID, float fX, float fY, float fZ);
void dbSetTerrainSplit(int iID, int iSplit);
void dbSetTerrainTiling(int iID, int iTile);
void dbSetTerrainLight(int iID, float fXDirection, float fYDirection, float fZDirection, float fRed, float fGreen, float fBlue, float fScale);
void dbSetTerrainTexture(int iID, int iBase, int iDetail);
void dbBuildTerrain(int iID);
float dbGetTerrainGroundHeight(int iID, float fX, float fZ);
float dbGetTerrainXSize(int iID);
float dbGetTerrainZSize(int iID);
void dbUpdateTerrain(void);
void dbSaveTerrain(const char* szFilename, int iID);
void dbLoadTerrain(const char* szFilename, int iID);
void dbDestroyTerrain(int iID);

// DarkBASIC Pro AdvancedMatrix terrains
void dbMakeTerrain(int iID, const char* szHeightmap);
void dbPositionTerrain(int iID, float fX, float fY, float fZ);
void dbDeleteTerrain(int iID);
int dbTerrainExist(int iID);
float dbGetTerrainHeight(int iID, float fX, float fZ);
float dbGetTotalTerrainHeight(int iID);
float dbTerrainPositionX(int iID);
float dbTerrainPositionY(int iID);
float dbTerrainPositionZ(int iID);
void dbTextureTerrain(int iID, int iImage);
