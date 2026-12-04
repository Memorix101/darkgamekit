#pragma once
// Operating system services the DarkGDK commands need beyond raylib.
// Implemented in DGKPlatformWin.cpp and DGKPlatformPosix.cpp, which do not include raylib.h
// (windows.h and raylib.h declare conflicting names).

#include <cstdint>
#include <string>
#include <vector>

std::string PlatformCommandLine();      // arguments after the program name
std::string PlatformExePath();          // full path of the running program
std::string PlatformWindowsDir();
std::string PlatformDocumentsDir();
std::vector<std::string> PlatformDrives(); // "C:\" ... on Windows, "/" elsewhere

// registry: folder is a path below HKEY_CURRENT_USER (or HKEY_LOCAL_MACHINE when !currentUser)
bool PlatformRegistryWriteInt(const std::string& folder, const std::string& key, int value, bool currentUser);
bool PlatformRegistryWriteString(const std::string& folder, const std::string& key, const std::string& value, bool currentUser);
int PlatformRegistryReadInt(const std::string& folder, const std::string& key, bool currentUser);
std::string PlatformRegistryReadString(const std::string& folder, const std::string& key, bool currentUser);

void PlatformMessageBox(const std::string& text, const std::string& caption);

// whether the executable brings its own window icon (a GLFW_ICON resource on Windows)
bool PlatformHasOwnIcon();

// dynamic libraries
uintptr_t PlatformLoadLibrary(const std::string& path);
void PlatformFreeLibrary(uintptr_t library);
void* PlatformGetProcAddress(uintptr_t library, const std::string& name);

// processes
bool PlatformOpenFile(const std::string& file, const std::string& arguments, const std::string& directory, bool wait); // like double-clicking
uintptr_t PlatformStartProcess(const std::string& file, const std::string& arguments, const std::string& directory, int priority);
bool PlatformProcessRunning(uintptr_t process);
void PlatformStopProcess(uintptr_t process);

// other windows
bool PlatformWindowExists(const std::string& title);
void PlatformWindowToFront(const std::string& title);
void PlatformWindowToBack(const std::string& title); // empty title: this program's window

// shared memory between programs
void PlatformFilemapWrite(const std::string& name, const std::string& data);
std::string PlatformFilemapRead(const std::string& name);

// memory in megabytes (0 when unknown)
int PlatformFreeSystemMemoryMB();
int PlatformTotalSystemMemoryMB();
