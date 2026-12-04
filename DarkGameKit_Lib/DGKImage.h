#pragma once
#include "DGKBase.h"

void dbLoadImage(const char* szFilename, int iImage);
void dbLoadImage(const char* szFilename, int iImage, int iTextureFlag);
void dbLoadImage(const char* szFilename, int iImage, int iTextureFlag, int iDivideTextureSize);
void dbLoadImage(const char* szFilename, int iImage, int iTextureFlag, int iDivideTextureSize, int iSilentError);
bool dbLoadImageEx(const char* szFilename, int iImage);
void dbSaveImage(const char* szFilename, int iImage);
void dbSaveImage(const char* szFilename, int iImage, int iCompressionMode);
void dbDeleteImage(int iImage);
void dbGetImage(int iImage, int iLeft, int iTop, int iRight, int iBottom);
void dbGetImage(int iImage, int iLeft, int iTop, int iRight, int iBottom, int iTextureFlag);
void dbPasteImage(int iImage, int iX, int iY);
void dbPasteImage(int iImage, int iX, int iY, int iTransparent);
void dbRotateImage(int iImage, int iAngle);
void dbStretchImage(int iImage, int iWidth, int iHeight);
void dbSetImageColorKey(int iRed, int iGreen, int iBlue);
void dbSetImageTranslucency(int iImage, int iPercent);
void dbSetImageAutoMipmap(int iGenerateMipmaps);
void dbClearInternalLightmaps(void);
void dbTransferImage(int iDestination, int iSource, int iTransferMode, int iMemblockAssistor);

int dbImageExist(int iImage);
int dbImageWidth(int iImage);
int dbImageHeight(int iImage);
inline bool dbGetImageExist(int iImage) { return dbImageExist(iImage) != 0; }
inline int dbGetImageWidth(int iImage) { return dbImageWidth(iImage); }
inline int dbGetImageHeight(int iImage) { return dbImageHeight(iImage); }

// direct pixel access (DarkGDK extension): lock, read / write, unlock to upload the changes
void dbLockImage(int iImage);
void dbUnlockImage(int iImage);
void dbWriteImage(int iImage, int iX, int iY, int iA, int iR, int iG, int iB);
void dbGetImage(int iImage, int iX, int iY, int* piR, int* piG, int* piB);

// icons (.ico files)
void dbSaveIconFromImage(const char* szFilename, int iImage);
uintptr_t dbLoadIcon(const char* szFilename);
void dbDeleteIcon(uintptr_t hIcon);
inline void dbFreeIcon(uintptr_t hIcon) { dbDeleteIcon(hIcon); }

// image blocks (packed image archives) are not supported; files are always read from disk
void dbOpenImageBlock(const char* szFilename, int iMode);
void dbCloseImageBlock(void);
void dbPerformChecklistForImageBlockFiles(void);
void dbExcludeFromImageBlock(const char* szPath);
int dbImageFileExist(const char* szFilename);
