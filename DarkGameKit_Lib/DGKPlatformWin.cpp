#if defined(_WIN32)
// Windows implementation of DGKPlatform.h. Must not include raylib.h.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <cstdio>
#include <cstdlib>
#include <map>

#include "DGKPlatform.h"

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "user32.lib")

std::string PlatformCommandLine()
{
	// skip the program name, which may be quoted
	const char* line = GetCommandLineA();
	if (*line == '"')
	{
		line++;
		while (*line && *line != '"') line++;
		if (*line) line++;
	}
	else
	{
		while (*line && *line != ' ') line++;
	}
	while (*line == ' ') line++;
	return line;
}

std::string PlatformExePath()
{
	char path[MAX_PATH] = {};
	GetModuleFileNameA(nullptr, path, MAX_PATH);
	return path;
}

std::string PlatformWindowsDir()
{
	char path[MAX_PATH] = {};
	GetWindowsDirectoryA(path, MAX_PATH);
	return path;
}

std::string PlatformDocumentsDir()
{
	char path[MAX_PATH] = {};
	if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_PERSONAL, nullptr, 0, path)))
		return path;
	return "";
}

std::vector<std::string> PlatformDrives()
{
	std::vector<std::string> drives;
	DWORD mask = GetLogicalDrives();
	for (int i = 0; i < 26; i++)
		if (mask & (1u << i))
			drives.push_back(std::string(1, (char)('A' + i)) + ":\\");
	return drives;
}

// ---------------------------------------------------------------------------
// registry
// ---------------------------------------------------------------------------
static HKEY Root(bool currentUser)
{
	return currentUser ? HKEY_CURRENT_USER : HKEY_LOCAL_MACHINE;
}

bool PlatformRegistryWriteInt(const std::string& folder, const std::string& key, int value, bool currentUser)
{
	DWORD data = (DWORD)value;
	return RegSetKeyValueA(Root(currentUser), folder.c_str(), key.c_str(), REG_DWORD, &data, sizeof(data)) == ERROR_SUCCESS;
}

bool PlatformRegistryWriteString(const std::string& folder, const std::string& key, const std::string& value, bool currentUser)
{
	return RegSetKeyValueA(Root(currentUser), folder.c_str(), key.c_str(), REG_SZ, value.c_str(), (DWORD)value.size() + 1) == ERROR_SUCCESS;
}

int PlatformRegistryReadInt(const std::string& folder, const std::string& key, bool currentUser)
{
	DWORD data = 0, size = sizeof(data);
	if (RegGetValueA(Root(currentUser), folder.c_str(), key.c_str(), RRF_RT_REG_DWORD, nullptr, &data, &size) != ERROR_SUCCESS)
		return 0;
	return (int)data;
}

std::string PlatformRegistryReadString(const std::string& folder, const std::string& key, bool currentUser)
{
	char buffer[4096] = {};
	DWORD size = sizeof(buffer);
	if (RegGetValueA(Root(currentUser), folder.c_str(), key.c_str(), RRF_RT_REG_SZ, nullptr, buffer, &size) != ERROR_SUCCESS)
		return "";
	return buffer;
}

void PlatformMessageBox(const std::string& text, const std::string& caption)
{
	// DGK_NO_DIALOGS=1 (automated tests): write the message to stderr instead of waiting for a click
	const char* noDialogs = std::getenv("DGK_NO_DIALOGS");
	if (noDialogs && *noDialogs && *noDialogs != '0')
	{
		std::fprintf(stderr, "%s: %s\n", caption.c_str(), text.c_str());
		std::fflush(stderr);
		return;
	}
	MessageBoxA(nullptr, text.c_str(), caption.c_str(), MB_OK | MB_ICONINFORMATION);
}

// a program built with its own icon (dgk_add_program ICON) has a GLFW_ICON resource, which GLFW
// gives the window
bool PlatformHasOwnIcon()
{
	return FindResourceA(GetModuleHandleA(nullptr), "GLFW_ICON", MAKEINTRESOURCEA(14)) != nullptr; // RT_GROUP_ICON
}

// ---------------------------------------------------------------------------
// dynamic libraries
// ---------------------------------------------------------------------------
uintptr_t PlatformLoadLibrary(const std::string& path)
{
	return (uintptr_t)LoadLibraryA(path.c_str());
}

void PlatformFreeLibrary(uintptr_t library)
{
	if (library)
		FreeLibrary((HMODULE)library);
}

void* PlatformGetProcAddress(uintptr_t library, const std::string& name)
{
	return library ? (void*)GetProcAddress((HMODULE)library, name.c_str()) : nullptr;
}

// ---------------------------------------------------------------------------
// processes
// ---------------------------------------------------------------------------
bool PlatformOpenFile(const std::string& file, const std::string& arguments, const std::string& directory, bool wait)
{
	SHELLEXECUTEINFOA info = { sizeof(info) };
	info.fMask = SEE_MASK_NOCLOSEPROCESS;
	info.lpFile = file.c_str();
	info.lpParameters = arguments.empty() ? nullptr : arguments.c_str();
	info.lpDirectory = directory.empty() ? nullptr : directory.c_str();
	info.nShow = SW_SHOWNORMAL;
	if (!ShellExecuteExA(&info))
		return false;
	if (info.hProcess)
	{
		if (wait)
			WaitForSingleObject(info.hProcess, INFINITE);
		CloseHandle(info.hProcess);
	}
	return true;
}

uintptr_t PlatformStartProcess(const std::string& file, const std::string& arguments, const std::string& directory, int priority)
{
	std::string commandLine = "\"" + file + "\"" + (arguments.empty() ? "" : " " + arguments);
	STARTUPINFOA startup = { sizeof(startup) };
	PROCESS_INFORMATION process = {};
	DWORD flags = priority > 0 ? HIGH_PRIORITY_CLASS : (priority < 0 ? IDLE_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS);
	if (!CreateProcessA(nullptr, commandLine.data(), nullptr, nullptr, FALSE, flags, nullptr,
	                    directory.empty() ? nullptr : directory.c_str(), &startup, &process))
		return 0;
	CloseHandle(process.hThread);
	return (uintptr_t)process.hProcess;
}

bool PlatformProcessRunning(uintptr_t process)
{
	DWORD code = 0;
	return process && GetExitCodeProcess((HANDLE)process, &code) && code == STILL_ACTIVE;
}

void PlatformStopProcess(uintptr_t process)
{
	if (!process)
		return;
	TerminateProcess((HANDLE)process, 0);
	CloseHandle((HANDLE)process);
}

// ---------------------------------------------------------------------------
// windows
// ---------------------------------------------------------------------------
bool PlatformWindowExists(const std::string& title)
{
	return FindWindowA(nullptr, title.c_str()) != nullptr;
}

void PlatformWindowToFront(const std::string& title)
{
	if (HWND window = FindWindowA(nullptr, title.c_str()))
		SetForegroundWindow(window);
}

void PlatformWindowToBack(const std::string& title)
{
	HWND window = title.empty() ? GetActiveWindow() : FindWindowA(nullptr, title.c_str());
	if (window)
		SetWindowPos(window, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

// ---------------------------------------------------------------------------
// file maps (named shared memory, 64 KB each)
// ---------------------------------------------------------------------------
static const DWORD filemapSize = 65536;
static std::map<std::string, HANDLE> filemaps;

static char* MapFilemap(const std::string& name)
{
	HANDLE handle = filemaps.count(name) ? filemaps[name] : nullptr;
	if (handle == nullptr)
	{
		handle = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, filemapSize, name.c_str());
		if (handle == nullptr)
			return nullptr;
		filemaps[name] = handle; // kept open so the data outlives the call
	}
	return (char*)MapViewOfFile(handle, FILE_MAP_ALL_ACCESS, 0, 0, filemapSize);
}

void PlatformFilemapWrite(const std::string& name, const std::string& data)
{
	if (char* view = MapFilemap(name))
	{
		size_t n = data.size() < filemapSize - 1 ? data.size() : filemapSize - 1;
		memcpy(view, data.data(), n);
		view[n] = 0;
		UnmapViewOfFile(view);
	}
}

std::string PlatformFilemapRead(const std::string& name)
{
	std::string data;
	if (char* view = MapFilemap(name))
	{
		data.assign(view, strnlen(view, filemapSize));
		UnmapViewOfFile(view);
	}
	return data;
}

int PlatformFreeSystemMemoryMB()
{
	MEMORYSTATUSEX status = { sizeof(status) };
	return GlobalMemoryStatusEx(&status) ? (int)(status.ullAvailPhys / (1024 * 1024)) : 0;
}

int PlatformTotalSystemMemoryMB()
{
	MEMORYSTATUSEX status = { sizeof(status) };
	return GlobalMemoryStatusEx(&status) ? (int)(status.ullTotalPhys / (1024 * 1024)) : 0;
}

#endif
