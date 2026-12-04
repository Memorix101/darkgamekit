#include "DGKSystem.h"
#include "DGKPlatform.h"

#include <cstdlib>

static std::map<int, uintptr_t> dllRef;
static std::string exitMessage, exitCaption;

// ---------------------------------------------------------------------------
// checklists
// ---------------------------------------------------------------------------
static const DGKChecklistItem* Item(int iIndex)
{
	return iIndex >= 1 && iIndex <= (int)checklist.size() ? &checklist[(size_t)iIndex - 1] : nullptr;
}

void dbEmptyChecklist(void) { checklist.clear(); }
int dbChecklistQuantity(void) { return (int)checklist.size(); }
int dbChecklistValueA(int iIndex) { const DGKChecklistItem* i = Item(iIndex); return i ? i->a : 0; }
int dbChecklistValueB(int iIndex) { const DGKChecklistItem* i = Item(iIndex); return i ? i->b : 0; }
int dbChecklistValueC(int iIndex) { const DGKChecklistItem* i = Item(iIndex); return i ? i->c : 0; }
int dbChecklistValueD(int iIndex) { const DGKChecklistItem* i = Item(iIndex); return i ? i->d : 0; }
float dbChecklistFValueA(int iIndex) { const DGKChecklistItem* i = Item(iIndex); return i ? i->fa : 0.0f; }
float dbChecklistFValueB(int iIndex) { const DGKChecklistItem* i = Item(iIndex); return i ? i->fb : 0.0f; }
float dbChecklistFValueC(int iIndex) { const DGKChecklistItem* i = Item(iIndex); return i ? i->fc : 0.0f; }
float dbChecklistFValueD(int iIndex) { const DGKChecklistItem* i = Item(iIndex); return i ? i->fd : 0.0f; }

char* dbChecklistString(int iIndex)
{
	const DGKChecklistItem* i = Item(iIndex);
	return DGKReturnString(i ? i->text : "");
}

// ---------------------------------------------------------------------------
// DLLs
// ---------------------------------------------------------------------------
void dbLoadDLL(const char* szFilename, int iDLL)
{
	dbDeleteDLL(iDLL);
	uintptr_t library = PlatformLoadLibrary(szFilename ? szFilename : "");
	if (library == 0)
	{
		std::cerr << "DarkGameKit: dbLoadDLL could not load \"" << (szFilename ? szFilename : "") << "\"\n";
		return;
	}
	dllRef[iDLL] = library;
}

void dbDeleteDLL(int iDLL)
{
	auto it = dllRef.find(iDLL);
	if (it != dllRef.end())
	{
		PlatformFreeLibrary(it->second);
		dllRef.erase(it);
	}
}

int dbDLLExist(int iDLL) { return dllRef.count(iDLL) ? 1 : 0; }

int dbDLLCallExist(int iDLL, const char* szFunction)
{
	auto it = dllRef.find(iDLL);
	return it != dllRef.end() && szFunction && PlatformGetProcAddress(it->second, szFunction) ? 1 : 0;
}

void* DGKDLLFunction(int iDLL, const char* szFunction)
{
	auto it = dllRef.find(iDLL);
	void* function = it != dllRef.end() && szFunction ? PlatformGetProcAddress(it->second, szFunction) : nullptr;
	if (function == nullptr)
		std::cerr << "DarkGameKit: dbCallDLL cannot find \"" << (szFunction ? szFunction : "") << "\" in DLL " << iDLL << "\n";
	return function;
}

uintptr_t dbCallDLLX(int iDLL, const char* szFunction, uintptr_t pParameters, unsigned int dwCount)
{
	const uintptr_t* p = (const uintptr_t*)pParameters;
	if (dwCount > 0 && p == nullptr)
		return 0;
	switch (dwCount)
	{
	case 0: return dbCallDLL(iDLL, szFunction);
	case 1: return dbCallDLL(iDLL, szFunction, p[0]);
	case 2: return dbCallDLL(iDLL, szFunction, p[0], p[1]);
	case 3: return dbCallDLL(iDLL, szFunction, p[0], p[1], p[2]);
	case 4: return dbCallDLL(iDLL, szFunction, p[0], p[1], p[2], p[3]);
	case 5: return dbCallDLL(iDLL, szFunction, p[0], p[1], p[2], p[3], p[4]);
	case 6: return dbCallDLL(iDLL, szFunction, p[0], p[1], p[2], p[3], p[4], p[5]);
	case 7: return dbCallDLL(iDLL, szFunction, p[0], p[1], p[2], p[3], p[4], p[5], p[6]);
	case 8: return dbCallDLL(iDLL, szFunction, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
	case 9: return dbCallDLL(iDLL, szFunction, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8]);
	case 10: return dbCallDLL(iDLL, szFunction, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8], p[9]);
	}
	std::cerr << "DarkGameKit: dbCallDLLX takes up to 10 parameters\n";
	return 0;
}

// ---------------------------------------------------------------------------
// memory
// ---------------------------------------------------------------------------
// graphics memory cannot be queried through OpenGL portably; system memory is reported instead
int dbSystemTMEMAvailable(void) { return PlatformFreeSystemMemoryMB(); }
int dbSystemDMEMAvailable(void) { return PlatformFreeSystemMemoryMB(); }
int dbSystemSMEMAvailable(void) { return PlatformFreeSystemMemoryMB(); }
int dbSystemSMEMAvailable(int iMode) { return iMode == 1 ? PlatformTotalSystemMemoryMB() : PlatformFreeSystemMemoryMB(); }

// ---------------------------------------------------------------------------
// exit prompt
// ---------------------------------------------------------------------------
static void ShowExitPrompt()
{
	if (!exitMessage.empty() || !exitCaption.empty())
		PlatformMessageBox(exitMessage, exitCaption);
}

void dbExitPrompt(const char* szMessage, const char* szCaption)
{
	static bool registered = false;
	exitMessage = szMessage ? szMessage : "";
	exitCaption = szCaption ? szCaption : "";
	if (!registered)
	{
		registered = true;
		std::atexit(ShowExitPrompt);
	}
}

void* dbGetGlobalStructure(void) { return nullptr; }
