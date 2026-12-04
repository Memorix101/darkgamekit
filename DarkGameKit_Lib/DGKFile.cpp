#include "DGKFile.h"
#include "DGKCore.h"
#include "DGKPlatform.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

static std::map<int, FILE*> fileRef;

static FILE* FindFile(int iFile)
{
	auto it = fileRef.find(iFile);
	return it != fileRef.end() ? it->second : nullptr;
}

static void FileError(const char* command, const std::string& detail)
{
	std::cerr << "DarkGameKit: " << command << ": " << detail << "\n";
}

static fs::path Path(const char* name)
{
	return fs::u8path(name ? name : "");
}

static std::string FormatTime(std::time_t t)
{
	char buffer[32];
	strftime(buffer, sizeof(buffer), "%m/%d/%y %H:%M:%S", localtime(&t));
	return buffer;
}

static std::time_t ToTimeT(fs::file_time_type time)
{
	using namespace std::chrono;
	auto system = time_point_cast<system_clock::duration>(time - fs::file_time_type::clock::now() + system_clock::now());
	return system_clock::to_time_t(system);
}

// ---------------------------------------------------------------------------
// directories
// ---------------------------------------------------------------------------
void dbSetDir(const char* szPath)
{
	std::error_code error;
	fs::current_path(Path(szPath), error);
	if (error)
		FileError(__func__, std::string("cannot change to \"") + (szPath ? szPath : "") + "\"");
}

char* dbGetDir(void)
{
	std::error_code error;
	return DGKReturnString(fs::current_path(error).u8string());
}

void dbDir(void)
{
	std::error_code error;
	for (const auto& entry : fs::directory_iterator(fs::current_path(error), error))
	{
		std::string name = entry.path().filename().u8string();
		dbPrint(entry.is_directory() ? "<" + name + ">" : name);
	}
}

void dbDriveList(void)
{
	for (const std::string& drive : PlatformDrives())
		dbPrint(drive);
}

void dbMakeDirectory(const char* szPath)
{
	std::error_code error;
	fs::create_directories(Path(szPath), error);
}

void dbDeleteDirectory(const char* szPath)
{
	std::error_code error;
	if (!fs::remove(Path(szPath), error))
		FileError(__func__, std::string("cannot delete \"") + (szPath ? szPath : "") + "\" (it must exist and be empty)");
}

void dbDeleteDirectory(const char* szPath, int iRecursive)
{
	if (!iRecursive)
		return dbDeleteDirectory(szPath);
	std::error_code error;
	fs::remove_all(Path(szPath), error);
}

int dbPathExist(const char* szPath)
{
	std::error_code error;
	return fs::is_directory(Path(szPath), error) ? 1 : 0;
}

void dbPerformChecklistForFiles(void)
{
	checklist.clear();
	std::error_code error;
	for (const auto& entry : fs::directory_iterator(fs::current_path(error), error))
	{
		DGKChecklistItem item;
		item.text = entry.path().filename().u8string();
		item.a = entry.is_directory() ? 1 : 0;
		checklist.push_back(item);
	}
}

void dbPerformChecklistForDrives(void)
{
	checklist.clear();
	for (const std::string& drive : PlatformDrives())
	{
		DGKChecklistItem item;
		item.text = drive;
		checklist.push_back(item);
	}
}

// ---------------------------------------------------------------------------
// find first / next
// ---------------------------------------------------------------------------
static std::vector<fs::directory_entry> findEntries;
static size_t findIndex = 0;

static const fs::directory_entry* FindCurrent()
{
	return findIndex < findEntries.size() ? &findEntries[findIndex] : nullptr;
}

void dbFindFirst(void)
{
	findEntries.clear();
	findIndex = 0;
	std::error_code error;
	for (const auto& entry : fs::directory_iterator(fs::current_path(error), error))
		findEntries.push_back(entry);
}

void dbFindNext(void)
{
	if (findIndex < findEntries.size())
		findIndex++;
}

char* dbGetFileName(void)
{
	const fs::directory_entry* entry = FindCurrent();
	return DGKReturnString(entry ? entry->path().filename().u8string() : "");
}

int dbGetFileType(void)
{
	const fs::directory_entry* entry = FindCurrent();
	if (entry == nullptr)
		return -1;
	std::error_code error;
	return entry->is_directory(error) ? 1 : 0;
}

char* dbGetFileDate(void)
{
	const fs::directory_entry* entry = FindCurrent();
	std::error_code error;
	return DGKReturnString(entry ? FormatTime(ToTimeT(entry->last_write_time(error))) : "");
}

char* dbGetFileCreation(void)
{
	return dbGetFileDate(); // creation times are not portable; the modification time is reported
}

// ---------------------------------------------------------------------------
// files
// ---------------------------------------------------------------------------
int dbFileExist(const char* szFilename)
{
	std::error_code error;
	return fs::is_regular_file(Path(szFilename), error) ? 1 : 0;
}

int dbFileSize(const char* szFilename)
{
	std::error_code error;
	auto size = fs::file_size(Path(szFilename), error);
	return error ? 0 : (int)size;
}

void dbMakeFile(const char* szFilename)
{
	std::ofstream file(Path(szFilename), std::ios::binary | std::ios::app);
}

void dbDeleteFile(const char* szFilename)
{
	std::error_code error;
	fs::remove(Path(szFilename), error);
}

void dbCopyFile(const char* szSource, const char* szDestination)
{
	std::error_code error;
	fs::copy_file(Path(szSource), Path(szDestination), fs::copy_options::overwrite_existing, error);
	if (error)
		FileError(__func__, error.message());
}

void dbRenameFile(const char* szSource, const char* szNewName)
{
	fs::path source = Path(szSource);
	fs::path target = Path(szNewName);
	if (!target.has_parent_path())
		target = source.parent_path() / target;
	std::error_code error;
	fs::rename(source, target, error);
	if (error)
		FileError(__func__, error.message());
}

void dbMoveFile(const char* szSource, const char* szDestination)
{
	fs::path target = Path(szDestination);
	std::error_code error;
	if (fs::is_directory(target, error))
		target /= Path(szSource).filename();
	fs::rename(Path(szSource), target, error);
	if (error)
	{
		// across drives rename fails; copy and delete instead
		fs::copy_file(Path(szSource), target, fs::copy_options::overwrite_existing, error);
		if (!error)
			fs::remove(Path(szSource), error);
		else
			FileError(__func__, error.message());
	}
}

int dbCanMakeFile(const char* szFilename)
{
	fs::path path = Path(szFilename);
	std::error_code error;
	if (fs::exists(path, error))
		return 0;
	{
		std::ofstream file(path, std::ios::binary);
		if (!file)
			return 0;
	}
	fs::remove(path, error);
	return 1;
}

void dbWriteByteToFile(const char* szFilename, int iPosition, int iByte)
{
	std::fstream file(Path(szFilename), std::ios::binary | std::ios::in | std::ios::out);
	if (!file)
		return FileError(__func__, std::string("cannot open \"") + szFilename + "\"");
	file.seekp(iPosition);
	file.put((char)iByte);
}

int dbReadByteFromFile(const char* szFilename, int iPosition)
{
	std::ifstream file(Path(szFilename), std::ios::binary);
	file.seekg(iPosition);
	int c = file.get();
	return c == EOF ? 0 : c;
}

// ---------------------------------------------------------------------------
// open files
// ---------------------------------------------------------------------------
static bool ValidFileNumber(const char* command, int iFile)
{
	if (iFile >= 1 && iFile <= 32)
		return true;
	FileError(command, "file number " + std::to_string(iFile) + " is out of range (1-32)");
	return false;
}

void dbOpenToRead(int iFile, const char* szFilename)
{
	if (!ValidFileNumber(__func__, iFile))
		return;
	dbCloseFile(iFile);
#if defined(_WIN32)
	FILE* file = _wfopen(Path(szFilename).c_str(), L"rb");
#else
	FILE* file = fopen(szFilename, "rb");
#endif
	if (file == nullptr)
		return FileError(__func__, std::string("cannot open \"") + szFilename + "\"");
	fileRef[iFile] = file;
}

void dbOpenToWrite(int iFile, const char* szFilename)
{
	if (!ValidFileNumber(__func__, iFile))
		return;
	if (dbFileExist(szFilename))
		return FileError(__func__, std::string("\"") + szFilename + "\" already exists (delete it first)");
	dbCloseFile(iFile);
#if defined(_WIN32)
	FILE* file = _wfopen(Path(szFilename).c_str(), L"wb");
#else
	FILE* file = fopen(szFilename, "wb");
#endif
	if (file == nullptr)
		return FileError(__func__, std::string("cannot create \"") + szFilename + "\"");
	fileRef[iFile] = file;
}

void dbCloseFile(int iFile)
{
	if (FILE* file = FindFile(iFile))
	{
		fclose(file);
		fileRef.erase(iFile);
	}
}

int dbFileOpen(int iFile) { return FindFile(iFile) ? 1 : 0; }

int dbFileEnd(int iFile)
{
	FILE* file = FindFile(iFile);
	if (file == nullptr)
		return 1;
	int c = fgetc(file);
	if (c == EOF)
		return 1;
	ungetc(c, file);
	return 0;
}

template <typename T>
static T ReadValue(int iFile)
{
	T value = {};
	if (FILE* file = FindFile(iFile))
		if (fread(&value, sizeof(T), 1, file) != 1)
			value = {};
	return value;
}

template <typename T>
static void WriteValue(int iFile, T value)
{
	if (FILE* file = FindFile(iFile))
		fwrite(&value, sizeof(T), 1, file);
}

int dbReadByte(int iFile) { return ReadValue<unsigned char>(iFile); }
int dbReadWord(int iFile) { return ReadValue<unsigned short>(iFile); }
int dbReadLong(int iFile) { return ReadValue<int>(iFile); }
int dbReadFile(int iFile) { return ReadValue<int>(iFile); }
float dbReadFloat(int iFile) { return ReadValue<float>(iFile); }

char* dbReadString(int iFile)
{
	std::string line;
	if (FILE* file = FindFile(iFile))
	{
		for (int c = fgetc(file); c != EOF; c = fgetc(file))
		{
			if (c == '\r')
			{
				int next = fgetc(file);
				if (next != '\n' && next != EOF)
					ungetc(next, file);
				break;
			}
			if (c == '\n' || c == 0)
				break;
			line += (char)c;
		}
	}
	return DGKReturnString(line);
}

unsigned char dbReadByte(int iFile, unsigned char* pByte) { unsigned char v = ReadValue<unsigned char>(iFile); if (pByte) *pByte = v; return v; }
unsigned short dbReadWord(int iFile, unsigned short* pWord) { unsigned short v = ReadValue<unsigned short>(iFile); if (pWord) *pWord = v; return v; }
int dbReadLong(int iFile, int* pLong) { int v = ReadValue<int>(iFile); if (pLong) *pLong = v; return v; }
int dbReadFile(int iFile, int* pInteger) { return dbReadLong(iFile, pInteger); }
float dbReadFloat(int iFile, float* pFloat) { float v = ReadValue<float>(iFile); if (pFloat) *pFloat = v; return v; }

char* dbReadString(int iFile, char* pString)
{
	char* line = dbReadString(iFile);
	if (pString)
		strcpy(pString, line);
	return line;
}

void dbSkipBytes(int iFile, int iBytes)
{
	if (FILE* file = FindFile(iFile))
		fseek(file, iBytes, SEEK_CUR);
}

void dbWriteByte(int iFile, int iValue) { WriteValue<unsigned char>(iFile, (unsigned char)iValue); }
void dbWriteWord(int iFile, int iValue) { WriteValue<unsigned short>(iFile, (unsigned short)iValue); }
void dbWriteLong(int iFile, int iValue) { WriteValue<int>(iFile, iValue); }
void dbWriteFile(int iFile, int iValue) { WriteValue<int>(iFile, iValue); }
void dbWriteFloat(int iFile, float fValue) { WriteValue<float>(iFile, fValue); }

void dbWriteString(int iFile, const char* szText)
{
	if (FILE* file = FindFile(iFile))
	{
		if (szText)
			fwrite(szText, 1, strlen(szText), file);
		fwrite("\r\n", 1, 2, file);
	}
}

// ---------------------------------------------------------------------------
// file and folder blocks
// Layout: name length (int), name bytes, data size (int), data bytes.
// A folder block is an entry count (int) followed by file blocks with relative names.
// ---------------------------------------------------------------------------
static void WriteBlock(FILE* file, const std::string& name, const std::vector<char>& data)
{
	int length = (int)name.size(), size = (int)data.size();
	fwrite(&length, sizeof(length), 1, file);
	fwrite(name.data(), 1, name.size(), file);
	fwrite(&size, sizeof(size), 1, file);
	if (size > 0)
		fwrite(data.data(), 1, data.size(), file);
}

static bool ReadBlock(FILE* file, std::string& name, std::vector<char>& data)
{
	int length = 0, size = 0;
	if (fread(&length, sizeof(length), 1, file) != 1 || length < 0)
		return false;
	name.resize((size_t)length);
	if (length > 0 && fread(name.data(), 1, (size_t)length, file) != (size_t)length)
		return false;
	if (fread(&size, sizeof(size), 1, file) != 1 || size < 0)
		return false;
	data.resize((size_t)size);
	return size == 0 || fread(data.data(), 1, (size_t)size, file) == (size_t)size;
}

static std::vector<char> LoadFileBytes(const fs::path& path)
{
	std::ifstream in(path, std::ios::binary);
	return std::vector<char>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

static void SaveFileBytes(const fs::path& path, const std::vector<char>& data)
{
	std::error_code error;
	if (path.has_parent_path())
		fs::create_directories(path.parent_path(), error);
	std::ofstream out(path, std::ios::binary);
	out.write(data.data(), (std::streamsize)data.size());
}

void dbWriteFileBlock(int iFile, const char* szFilename)
{
	FILE* file = FindFile(iFile);
	if (file == nullptr)
		return;
	WriteBlock(file, Path(szFilename).filename().u8string(), LoadFileBytes(Path(szFilename)));
}

// Extracts the next file block to szFilename (or its stored name when szFilename is empty)
void dbReadFileBlock(int iFile, const char* szFilename)
{
	FILE* file = FindFile(iFile);
	std::string name;
	std::vector<char> data;
	if (file == nullptr || !ReadBlock(file, name, data))
		return;
	SaveFileBytes(szFilename && szFilename[0] ? Path(szFilename) : fs::u8path(name), data);
}

void dbWriteDirBlock(int iFile, const char* szFolder)
{
	FILE* file = FindFile(iFile);
	if (file == nullptr)
		return;
	fs::path root = Path(szFolder);
	std::vector<fs::path> files;
	std::error_code error;
	for (const auto& entry : fs::recursive_directory_iterator(root, error))
		if (entry.is_regular_file())
			files.push_back(entry.path());

	int count = (int)files.size();
	fwrite(&count, sizeof(count), 1, file);
	for (const fs::path& path : files)
		WriteBlock(file, fs::relative(path, root, error).generic_u8string(), LoadFileBytes(path));
}

void dbReadDirBlock(int iFile, const char* szFolder)
{
	FILE* file = FindFile(iFile);
	int count = 0;
	if (file == nullptr || fread(&count, sizeof(count), 1, file) != 1)
		return;
	fs::path root = Path(szFolder);
	for (int i = 0; i < count; i++)
	{
		std::string name;
		std::vector<char> data;
		if (!ReadBlock(file, name, data))
			return;
		SaveFileBytes(root / fs::u8path(name), data);
	}
}

// ---------------------------------------------------------------------------
// memblocks
// ---------------------------------------------------------------------------
// dbWriteMemblock stores the size first, so dbReadMemblock can restore the memblock
void dbReadMemblock(int iFile, int iMemblock)
{
	FILE* file = FindFile(iFile);
	int size = 0;
	if (file == nullptr || fread(&size, sizeof(size), 1, file) != 1 || size < 0)
		return;
	std::vector<unsigned char> data((size_t)size);
	if (size > 0 && fread(data.data(), 1, (size_t)size, file) != (size_t)size)
		return;
	memblockRef[iMemblock] = std::move(data);
}

void dbWriteMemblock(int iFile, int iMemblock)
{
	FILE* file = FindFile(iFile);
	std::vector<unsigned char>* memblock = FindMemblock(iMemblock);
	if (file == nullptr || memblock == nullptr)
		return;
	int size = (int)memblock->size();
	fwrite(&size, sizeof(size), 1, file);
	fwrite(memblock->data(), 1, memblock->size(), file);
}

// Reads the rest of the file into a new memblock
void dbMakeMemblockFromFile(int iMemblock, int iFile)
{
	FILE* file = FindFile(iFile);
	if (file == nullptr)
		return;
	long start = ftell(file);
	fseek(file, 0, SEEK_END);
	long end = ftell(file);
	fseek(file, start, SEEK_SET);
	std::vector<unsigned char> data((size_t)std::max(0L, end - start));
	if (!data.empty() && fread(data.data(), 1, data.size(), file) != data.size())
		return;
	memblockRef[iMemblock] = std::move(data);
}

void dbMakeFileFromMemblock(int iFile, int iMemblock)
{
	FILE* file = FindFile(iFile);
	std::vector<unsigned char>* memblock = FindMemblock(iMemblock);
	if (file && memblock)
		fwrite(memblock->data(), 1, memblock->size(), file);
}

// ---------------------------------------------------------------------------
// programs
// ---------------------------------------------------------------------------
static std::string Str(const char* text) { return text ? text : ""; }

void dbExecuteFile(const char* szFilename, const char* szCommandLine, const char* szDirectory)
{
	dbExecuteFile(szFilename, szCommandLine, szDirectory, 0);
}

void dbExecuteFile(const char* szFilename, const char* szCommandLine, const char* szDirectory, int iWait)
{
	if (!PlatformOpenFile(Str(szFilename), Str(szCommandLine), Str(szDirectory), iWait != 0))
		FileError(__func__, "cannot run \"" + Str(szFilename) + "\"");
}

uintptr_t dbExecuteExecutable(const char* szFilename, const char* szCommandLine, const char* szDirectory)
{
	return dbExecuteExecutable(szFilename, szCommandLine, szDirectory, 0);
}

uintptr_t dbExecuteExecutable(const char* szFilename, const char* szCommandLine, const char* szDirectory, int iPriority)
{
	return PlatformStartProcess(Str(szFilename), Str(szCommandLine), Str(szDirectory), iPriority);
}

void dbStopExecutable(uintptr_t hProcess) { PlatformStopProcess(hProcess); }
int dbExecutableRunning(uintptr_t hProcess) { return PlatformProcessRunning(hProcess) ? 1 : 0; }

void dbWriteFilemapValue(const char* szName, unsigned int dwValue) { PlatformFilemapWrite(Str(szName), std::to_string(dwValue)); }
void dbWriteFilemapString(const char* szName, const char* szText) { PlatformFilemapWrite(Str(szName), Str(szText)); }
unsigned int dbReadFilemapValue(const char* szName) { return (unsigned int)strtoul(PlatformFilemapRead(Str(szName)).c_str(), nullptr, 10); }
char* dbReadFilemapString(const char* szName) { return DGKReturnString(PlatformFilemapRead(Str(szName))); }

char* dbAppname(void) { return DGKReturnString(PlatformExePath()); }
char* dbWindir(void) { return DGKReturnString(PlatformWindowsDir()); }
char* dbMyDocDir(void) { return DGKReturnString(PlatformDocumentsDir()); }
