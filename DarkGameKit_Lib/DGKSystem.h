#pragma once
#include "DGKBase.h"

// checklists (filled by the dbPerformChecklistFor... commands). Indices start at 1.
void dbEmptyChecklist(void);
int dbChecklistQuantity(void);
int dbChecklistValueA(int iIndex);
int dbChecklistValueB(int iIndex);
int dbChecklistValueC(int iIndex);
int dbChecklistValueD(int iIndex);
float dbChecklistFValueA(int iIndex);
float dbChecklistFValueB(int iIndex);
float dbChecklistFValueC(int iIndex);
float dbChecklistFValueD(int iIndex);
char* dbChecklistString(int iIndex);
inline char* dbChecklistString$(int iIndex) { return dbChecklistString(iIndex); }

// DLLs. Arguments and the result are passed as pointer-sized integers.
void dbLoadDLL(const char* szFilename, int iDLL);
void dbDeleteDLL(int iDLL);
int dbDLLExist(int iDLL);
int dbDLLCallExist(int iDLL, const char* szFunction);
inline void dbDLLDelete(int iDLL) { dbDeleteDLL(iDLL); }
inline int dbExistDLL(int iDLL) { return dbDLLExist(iDLL); }
void* DGKDLLFunction(int iDLL, const char* szFunction); // nullptr (with a message) when not found

template <typename... Args>
uintptr_t dbCallDLL(int iDLL, const char* szFunction, Args... args)
{
	static_assert(sizeof...(Args) <= 10, "dbCallDLL takes up to 10 parameters");
	using Function = uintptr_t (*)(decltype((uintptr_t)args)...);
	void* function = DGKDLLFunction(iDLL, szFunction);
	return function ? ((Function)function)((uintptr_t)args...) : 0;
}

uintptr_t dbCallDLLX(int iDLL, const char* szFunction, uintptr_t pParameters, unsigned int dwCount);

// memory in megabytes
int dbSystemTMEMAvailable(void);
int dbSystemDMEMAvailable(void);
int dbSystemSMEMAvailable(void);
int dbSystemSMEMAvailable(int iMode);  // 0 free, 1 total
inline int dbSystemTmemAvailable(void) { return dbSystemTMEMAvailable(); }
inline int dbSystemDmemAvailable(void) { return dbSystemDMEMAvailable(); }
inline int dbSystemSmemAvailable(void) { return dbSystemSMEMAvailable(); }

// shows a message box when the program ends
void dbExitPrompt(const char* szMessage, const char* szCaption);

void* dbGetGlobalStructure(void);
