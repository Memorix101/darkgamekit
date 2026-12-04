#pragma once
#include "DGKBase.h"

// directories
void dbSetDir(const char* szPath);
inline void dbCD(const char* szPath) { dbSetDir(szPath); }
char* dbGetDir(void);
void dbDir(void);                        // prints the current directory's contents
void dbDriveList(void);                  // prints the available drives
void dbMakeDirectory(const char* szPath);
void dbDeleteDirectory(const char* szPath);
void dbDeleteDirectory(const char* szPath, int iRecursive);
int dbPathExist(const char* szPath);
void dbPerformChecklistForFiles(void);   // entries of the current directory; value A is 1 for folders
void dbPerformChecklistForDrives(void);
inline void dbPerformCheckListForFiles(void) { dbPerformChecklistForFiles(); }
inline void dbPerformCheckListForDrives(void) { dbPerformChecklistForDrives(); }

// walking the current directory
void dbFindFirst(void);
void dbFindNext(void);
char* dbGetFileName(void);
int dbGetFileType(void);                 // 0 file, 1 directory, -1 no more entries
char* dbGetFileDate(void);
char* dbGetFileCreation(void);

// files
int dbFileExist(const char* szFilename);
int dbFileSize(const char* szFilename);
void dbMakeFile(const char* szFilename);
void dbDeleteFile(const char* szFilename);
void dbCopyFile(const char* szSource, const char* szDestination);
void dbRenameFile(const char* szSource, const char* szNewName);
void dbMoveFile(const char* szSource, const char* szDestination);
int dbCanMakeFile(const char* szFilename);
void dbWriteByteToFile(const char* szFilename, int iPosition, int iByte);
int dbReadByteFromFile(const char* szFilename, int iPosition);

// open files (numbers 1 to 32). As in DarkBASIC, dbOpenToWrite fails when the file already exists.
void dbOpenToRead(int iFile, const char* szFilename);
void dbOpenToWrite(int iFile, const char* szFilename);
void dbCloseFile(int iFile);
int dbFileOpen(int iFile);
int dbFileEnd(int iFile);
int dbReadByte(int iFile);
int dbReadWord(int iFile);
int dbReadLong(int iFile);
int dbReadFile(int iFile);               // a 4-byte integer, like dbReadLong
float dbReadFloat(int iFile);
char* dbReadString(int iFile);           // up to the next carriage return / line feed
unsigned char dbReadByte(int iFile, unsigned char* pByte);
unsigned short dbReadWord(int iFile, unsigned short* pWord);
int dbReadLong(int iFile, int* pLong);
int dbReadFile(int iFile, int* pInteger);
float dbReadFloat(int iFile, float* pFloat);
char* dbReadString(int iFile, char* pString); // pString must have room for the line
void dbSkipBytes(int iFile, int iBytes);
void dbWriteByte(int iFile, int iValue);
void dbWriteWord(int iFile, int iValue);
void dbWriteLong(int iFile, int iValue);
void dbWriteFile(int iFile, int iValue);
void dbWriteFloat(int iFile, float fValue);
void dbWriteString(int iFile, const char* szText); // followed by carriage return / line feed

// whole files and folders packed into an open file
void dbWriteFileBlock(int iFile, const char* szFilename);
void dbReadFileBlock(int iFile, const char* szFilename);
void dbWriteDirBlock(int iFile, const char* szFolder);
void dbReadDirBlock(int iFile, const char* szFolder);

// memblocks and files
void dbReadMemblock(int iFile, int iMemblock);
void dbWriteMemblock(int iFile, int iMemblock);
void dbMakeMemblockFromFile(int iMemblock, int iFile);
void dbMakeFileFromMemblock(int iFile, int iMemblock);

// programs
void dbExecuteFile(const char* szFilename, const char* szCommandLine, const char* szDirectory);
void dbExecuteFile(const char* szFilename, const char* szCommandLine, const char* szDirectory, int iWait);
uintptr_t dbExecuteExecutable(const char* szFilename, const char* szCommandLine, const char* szDirectory);
uintptr_t dbExecuteExecutable(const char* szFilename, const char* szCommandLine, const char* szDirectory, int iPriority);
void dbStopExecutable(uintptr_t hProcess);
int dbExecutableRunning(uintptr_t hProcess);

// values shared with other programs
void dbWriteFilemapValue(const char* szName, unsigned int dwValue);
void dbWriteFilemapString(const char* szName, const char* szText);
unsigned int dbReadFilemapValue(const char* szName);
char* dbReadFilemapString(const char* szName);

// system folders
char* dbAppname(void);
char* dbWindir(void);
char* dbMyDocDir(void);
inline char* dbAppName(void) { return dbAppname(); }
inline char* dbAppName$(void) { return dbAppname(); }
inline char* dbWinDir(void) { return dbWindir(); }
inline char* dbWinDir$(void) { return dbWindir(); }
inline char* dbMyDocDir$(void) { return dbMyDocDir(); }
inline char* dbGetDir$(void) { return dbGetDir(); }
inline char* dbGetFileName$(void) { return dbGetFileName(); }
inline char* dbGetFileDate$(void) { return dbGetFileDate(); }
inline char* dbGetFileCreation$(void) { return dbGetFileCreation(); }
