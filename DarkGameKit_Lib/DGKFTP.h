#pragma once
#include "DGKBase.h"

// FTP (DBPro's WinInet commands, here over DarkGameKit's own sockets: see DGKFTP.cpp)

void dbFTPConnect(const char* szString, const char* szString2, const char* szString3);
void dbFTPConnect(const char* szString, const char* szString2, const char* szString3, int iUseWindow);
void dbFTPDisconnect(void);
void dbFTPDisconnect(int iFlag);
void dbFTPSetDir(const char* szString);
void dbFTPPutFile(const char* szString);
void dbFTPGetFile(const char* szString, const char* szString2);
void dbFTPGetFile(const char* szString, const char* szString2, int iFlag);
void dbFTPDeleteFile(const char* szString);
void dbFTPFindFirst(void);
void dbFTPFindNext(void);
void dbFTPTerminate(void);
void dbFTPProceed(void);

char* dbGetFTPError(void);
char* dbGetFTPDir(void);
char* dbGetFTPFileName(void);
int dbGetFTPFileType(void);
int dbGetFTPFileSize(void);
int dbGetFTPProgress(void);
int dbGetFTPStatus(void);
int dbGetFTPFailure(void);
