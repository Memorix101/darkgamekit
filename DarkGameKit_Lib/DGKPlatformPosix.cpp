#if !defined(_WIN32)
// Linux / macOS implementation of DGKPlatform.h. Windows-only services do nothing here.
#include <dlfcn.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#include "DGKPlatform.h"

std::string PlatformCommandLine()
{
#if defined(__linux__)
	std::ifstream file("/proc/self/cmdline", std::ios::binary);
	std::string all((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	std::string result;
	size_t start = all.find('\0');
	while (start != std::string::npos && start + 1 < all.size())
	{
		size_t end = all.find('\0', start + 1);
		if (!result.empty()) result += ' ';
		result += all.substr(start + 1, end - start - 1);
		start = end;
	}
	return result;
#else
	return "";
#endif
}

std::string PlatformExePath()
{
	char path[4096] = {};
#if defined(__APPLE__)
	uint32_t size = sizeof(path);
	_NSGetExecutablePath(path, &size);
#else
	ssize_t n = readlink("/proc/self/exe", path, sizeof(path) - 1);
	if (n > 0) path[n] = 0;
#endif
	return path;
}

std::string PlatformWindowsDir() { return ""; }

std::string PlatformDocumentsDir()
{
	const char* home = getenv("HOME");
	return home ? std::string(home) + "/Documents" : "";
}

std::vector<std::string> PlatformDrives() { return { "/" }; }

bool PlatformRegistryWriteInt(const std::string&, const std::string&, int, bool) { return false; }
bool PlatformRegistryWriteString(const std::string&, const std::string&, const std::string&, bool) { return false; }
int PlatformRegistryReadInt(const std::string&, const std::string&, bool) { return 0; }
std::string PlatformRegistryReadString(const std::string&, const std::string&, bool) { return ""; }

void PlatformMessageBox(const std::string& text, const std::string& caption)
{
	fprintf(stderr, "%s: %s\n", caption.c_str(), text.c_str());
}

bool PlatformHasOwnIcon() { return false; }

uintptr_t PlatformLoadLibrary(const std::string& path) { return (uintptr_t)dlopen(path.c_str(), RTLD_NOW); }
void PlatformFreeLibrary(uintptr_t library) { if (library) dlclose((void*)library); }
void* PlatformGetProcAddress(uintptr_t library, const std::string& name) { return library ? dlsym((void*)library, name.c_str()) : nullptr; }

bool PlatformOpenFile(const std::string& file, const std::string& arguments, const std::string& directory, bool wait)
{
#if defined(__APPLE__)
	std::string command = "open \"" + file + "\"";
#else
	std::string command = "\"" + file + "\"";
#endif
	if (!arguments.empty()) command += " " + arguments;
	if (!directory.empty()) command = "cd \"" + directory + "\" && " + command;
	if (!wait) command += " &";
	return system(command.c_str()) == 0;
}

uintptr_t PlatformStartProcess(const std::string& file, const std::string& arguments, const std::string& directory, int)
{
	pid_t pid = fork();
	if (pid == 0)
	{
		if (!directory.empty() && chdir(directory.c_str()) != 0)
			_exit(127);
		std::string command = "\"" + file + "\" " + arguments;
		execl("/bin/sh", "sh", "-c", command.c_str(), (char*)nullptr);
		_exit(127);
	}
	return pid > 0 ? (uintptr_t)pid : 0;
}

bool PlatformProcessRunning(uintptr_t process)
{
	if (!process) return false;
	int status = 0;
	return waitpid((pid_t)process, &status, WNOHANG) == 0;
}

void PlatformStopProcess(uintptr_t process)
{
	if (process) kill((pid_t)process, SIGTERM);
}

bool PlatformWindowExists(const std::string&) { return false; }
void PlatformWindowToFront(const std::string&) {}
void PlatformWindowToBack(const std::string&) {}

// file maps only work within this program here
static std::map<std::string, std::string> filemaps;
void PlatformFilemapWrite(const std::string& name, const std::string& data) { filemaps[name] = data; }
std::string PlatformFilemapRead(const std::string& name) { return filemaps.count(name) ? filemaps[name] : ""; }

int PlatformFreeSystemMemoryMB()
{
	long pages = sysconf(_SC_AVPHYS_PAGES), size = sysconf(_SC_PAGE_SIZE);
	return pages > 0 && size > 0 ? (int)((long long)pages * size / (1024 * 1024)) : 0;
}

int PlatformTotalSystemMemoryMB()
{
	long pages = sysconf(_SC_PHYS_PAGES), size = sysconf(_SC_PAGE_SIZE);
	return pages > 0 && size > 0 ? (int)((long long)pages * size / (1024 * 1024)) : 0;
}

#endif
