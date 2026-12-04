// FTP commands, following DBPro's ftp.cpp (which used WinInet): a passive mode connection on
// port 21 (or the port after "host:"), binary transfers, the file listing of FIND FIRST/NEXT
// (type 0 file, 1 folder, -1 when there are no more), GET FTP FAILURE / GET FTP ERROR$ (the
// server's reply to the first command that failed since the last check), and the download in
// steps: FTP GET FILE with a flag other than 0 opens the file and each FTP PROCEED fetches up
// to 3 KB of it (DBPro's grab size; the flag only stands in for the file size when the listing
// does not show it). GET FTP PROGRESS is the percentage, and -1 once the file is complete;
// a download that stalls for 10 seconds fails. Two things follow DBPro's documentation rather
// than its code: GET FTP DIR$ returns the current folder (DBPro's left the string unchanged)
// and FTP PUT FILE stores the file under its name in the current folder (DBPro's sent the
// local path as given). There are no dial-up connections, so the window and dial-up flags of
// FTP CONNECT and FTP DISCONNECT do nothing.

#include "DGKFTP.h"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <vector>

#include "DGKSocket.h"

#if !defined(_WIN32)
#include <strings.h> // strcasecmp
#endif

namespace
{
	using dgksock::Socket;
	constexpr Socket noSocket = dgksock::invalid;
	constexpr int replyTimeoutMs = 30000;
	constexpr int dataTimeoutMs = 10000;

	long long Now()
	{
		return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}

	void Warn(const char* text) { std::cerr << "DarkGameKit: " << text << "\n"; }

	struct Entry { std::string name; int type; int size; };

	// DBPro's globals (ftp.cpp)
	int ftpStatus = 0;
	std::string ftpFileName;
	int ftpFileType = 0;
	int ftpFileSize = 0;
	int ftpProgress = 0;
	std::string ftpLastError;
	int ftpCommandFailed = 0;

	// the connection
	Socket control = noSocket;
	std::string controlIn;
	std::string serverAddress;
	std::string lastReply;
	char transferType = 0;

	// FIND FIRST / NEXT
	bool findOpen = false;
	std::vector<Entry> listing;
	size_t findIndex = 0;

	// the download in steps
	Socket download = noSocket;
	FILE* localFile = nullptr;
	std::string storedLocalFile;
	unsigned int fileByteCount = 0, lastFileByteCount = 0;
	long long lastProgressTime = 0;
	int progressBuffered = 0, progressFileSize = 0;

	std::string returnString;

	// ---------------------------------------------------------------------------
	// control connection
	// ---------------------------------------------------------------------------
	bool ReadLine(std::string& line, int timeoutMs)
	{
		long long end = Now() + timeoutMs;
		for (;;)
		{
			size_t newline = controlIn.find('\n');
			if (newline != std::string::npos)
			{
				line = controlIn.substr(0, newline);
				if (!line.empty() && line.back() == '\r')
					line.pop_back();
				controlIn.erase(0, newline + 1);
				return true;
			}
			long long left = end - Now();
			std::vector<Socket> readable;
			if (control == noSocket || left < 0 || !dgksock::Wait({ control }, {}, (int)left, &readable, nullptr))
				return false;
			char buffer[2048];
			int got = dgksock::Recv(control, buffer, sizeof(buffer));
			if (got <= 0)
				return false;
			controlIn.append(buffer, (size_t)got);
		}
	}

	int ReplyCode(const std::string& line)
	{
		if (line.size() < 3 || !isdigit((unsigned char)line[0]) || !isdigit((unsigned char)line[1]) || !isdigit((unsigned char)line[2]))
			return 0;
		return atoi(line.substr(0, 3).c_str());
	}

	// One reply (several lines for "123-" ... "123 "): its code, 0 when the connection broke
	int ReadReply(int timeoutMs = replyTimeoutMs)
	{
		std::string line;
		if (!ReadLine(line, timeoutMs))
			return 0;
		std::string text = line;
		int code = ReplyCode(line);
		if (code && line.size() > 3 && line[3] == '-')
		{
			std::string end = line.substr(0, 3) + " ";
			while (ReadLine(line, timeoutMs))
			{
				text += "\r\n" + line;
				if (line.compare(0, 4, end) == 0)
					break;
			}
		}
		lastReply = text;
		return code;
	}

	// Replies nobody waited for (after an aborted download) would answer the next command
	void DrainControl()
	{
		std::vector<Socket> readable;
		while (control != noSocket && dgksock::Wait({ control }, {}, 0, &readable, nullptr))
		{
			char buffer[2048];
			int got = dgksock::Recv(control, buffer, sizeof(buffer));
			if (got <= 0)
				break;
			controlIn.append(buffer, (size_t)got);
		}
		std::string line;
		while (controlIn.find('\n') != std::string::npos && ReadLine(line, 0)) {}
	}

	int Command(const std::string& command)
	{
		if (control == noSocket)
			return 0;
		DrainControl();
		std::string line = command + "\r\n";
		if (!dgksock::SendAll(control, line.data(), (int)line.size(), replyTimeoutMs))
			return 0;
		return ReadReply();
	}

	void CloseControl()
	{
		dgksock::Close(control);
		control = noSocket;
		controlIn.clear();
		transferType = 0;
	}

	// DBPro's ReportError: the first failure keeps the server's reply until GET FTP FAILURE
	void ReportError(const std::string& fallback = "")
	{
		if (ftpCommandFailed == 0)
		{
			ftpLastError = lastReply.empty() ? fallback : lastReply;
			ftpCommandFailed = 1;
			ftpFileType = -1;
		}
	}

	bool SetType(char type)
	{
		if (transferType == type)
			return true;
		if (Command(std::string("TYPE ") + type) / 100 != 2)
			return false;
		transferType = type;
		return true;
	}

	// A passive data connection (EPSV, else PASV; the address is always the server's)
	Socket OpenData()
	{
		int port = 0;
		if (Command("EPSV") == 229)
		{
			size_t open = lastReply.find("(|||");
			if (open != std::string::npos)
				port = atoi(lastReply.c_str() + open + 4);
		}
		if (port == 0 && Command("PASV") == 227)
		{
			size_t open = lastReply.find('(');
			int h[6];
			if (open != std::string::npos && sscanf(lastReply.c_str() + open + 1, "%d,%d,%d,%d,%d,%d", &h[0], &h[1], &h[2], &h[3], &h[4], &h[5]) == 6)
				port = h[4] * 256 + h[5];
		}
		if (port <= 0)
			return noSocket;
		return dgksock::TcpConnect(serverAddress, port, dataTimeoutMs);
	}

	// Starts a transfer: the data connection once the server accepted the command
	Socket StartTransfer(char type, const std::string& command)
	{
		if (control == noSocket || !SetType(type))
			return noSocket;
		Socket data = OpenData();
		if (data == noSocket)
			return noSocket;
		int code = Command(command);
		if (code != 125 && code != 150)
		{
			dgksock::Close(data);
			return noSocket;
		}
		return data;
	}

	bool FinishTransfer(Socket data)
	{
		dgksock::Close(data);
		return ReadReply() / 100 == 2;
	}

	// Reads up to size bytes, waiting for them: the count, 0 at the end, -1 on failure
	int ReadData(Socket data, char* buffer, int size)
	{
		int total = 0;
		while (total < size)
		{
			std::vector<Socket> readable;
			if (!dgksock::Wait({ data }, {}, dataTimeoutMs, &readable, nullptr))
				return total > 0 ? total : -1;
			int got = dgksock::Recv(data, buffer + total, size - total);
			if (got == 0)
				break;
			if (got < 0)
				return got == dgksock::wouldBlock ? total : -1;
			total += got;
		}
		return total;
	}

	// DBPro's FtpIfNoConnectionTerminate: disconnects when the server no longer answers
	void Disconnect();
	void IfNoConnectionTerminate()
	{
		std::string reply = lastReply;
		if (Command("CWD .") / 100 != 2)
			Disconnect();
		lastReply = reply;
	}

	// ---------------------------------------------------------------------------
	// file listings (Unix "ls -l" and DOS/IIS styles, as WinInet read them)
	// ---------------------------------------------------------------------------
	bool ParseListLine(const std::string& line, Entry& entry)
	{
		std::vector<std::pair<size_t, size_t>> tokens; // start, end
		for (size_t i = 0; i < line.size();)
		{
			while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) i++;
			if (i >= line.size()) break;
			size_t start = i;
			while (i < line.size() && line[i] != ' ' && line[i] != '\t') i++;
			tokens.push_back({ start, i });
		}
		auto token = [&](size_t i) { return line.substr(tokens[i].first, tokens[i].second - tokens[i].first); };
		auto toSize = [](const std::string& text) {
			unsigned long long size = strtoull(text.c_str(), nullptr, 10);
			return size > 0xFFFFFFFFull ? 0 : (int)(unsigned int)size; // DBPro: 0 for a very big file
		};
		if (tokens.size() >= 4 && isdigit((unsigned char)line[0])) // 01-31-24  10:00AM  <DIR>  name
		{
			std::string third = token(2);
			entry.type = third == "<DIR>" ? 1 : 0;
			entry.size = entry.type ? 0 : toSize(third);
			entry.name = line.substr(tokens[3].first);
			return true;
		}
		if (tokens.size() >= 9 && strchr("-dlbcps", line[0])) // drwxr-xr-x 2 user group 4096 Jan 1 12:00 name
		{
			entry.type = line[0] == 'd' ? 1 : 0;
			entry.size = toSize(token(4));
			entry.name = line.substr(tokens[8].first);
			if (line[0] == 'l')
			{
				size_t arrow = entry.name.find(" -> ");
				if (arrow != std::string::npos)
					entry.name.resize(arrow);
			}
			return true;
		}
		return false;
	}

	void CopyFileDataOver(const Entry& entry)
	{
		ftpFileType = entry.type;
		ftpFileName = entry.name;
		ftpFileSize = entry.size;
	}

	void CloseFind()
	{
		findOpen = false;
		listing.clear();
		findIndex = 0;
	}

	bool FindFirst()
	{
		CloseFind();
		Socket data = StartTransfer('A', "LIST");
		bool ok = data != noSocket;
		std::string text;
		if (ok)
		{
			char buffer[4096];
			int got;
			while ((got = ReadData(data, buffer, sizeof(buffer))) > 0)
				text.append(buffer, (size_t)got);
			ok = got == 0 && FinishTransfer(data);
		}
		if (ok)
		{
			size_t at = 0;
			while (at < text.size())
			{
				size_t newline = text.find('\n', at);
				std::string line = text.substr(at, newline == std::string::npos ? std::string::npos : newline - at);
				at = newline == std::string::npos ? text.size() : newline + 1;
				if (!line.empty() && line.back() == '\r')
					line.pop_back();
				Entry entry;
				if (ParseListLine(line, entry) && entry.name != "." && entry.name != "..")
					listing.push_back(entry);
			}
		}
		if (ok && !listing.empty())
		{
			findOpen = true;
			CopyFileDataOver(listing[0]);
			return true;
		}
		ReportError(ok ? "no files" : "");
		IfNoConnectionTerminate();
		return false;
	}

	bool FindNext()
	{
		if (!findOpen)
			return false;
		if (++findIndex < listing.size())
		{
			CopyFileDataOver(listing[findIndex]);
			return true;
		}
		CloseFind();
		ftpFileType = -1;
		IfNoConnectionTerminate();
		return false;
	}

	// ---------------------------------------------------------------------------
	// downloads
	// ---------------------------------------------------------------------------
	void DownloadFailure()
	{
		if (localFile)
		{
			fclose(localFile);
			localFile = nullptr;
			fileByteCount = 0;
			std::error_code error;
			std::filesystem::remove(std::filesystem::u8path(storedLocalFile), error);
			storedLocalFile.clear();
		}
		if (download != noSocket)
		{
			dgksock::Close(download);
			download = noSocket;
			ftpProgress = -1;
			ReadReply(1000); // the server reports the aborted transfer
		}
	}

	void ControlDownload(int grabSize)
	{
		if (download == noSocket)
			return;
		if (grabSize == 0)
			grabSize = 3 * 1024;
		std::vector<char> buffer((size_t)grabSize);
		int total = 0;
		bool ok = true;
		for (int grab = grabSize / 1024; grab > 0; grab--)
		{
			int got = ReadData(download, buffer.data() + total, 1024);
			if (got < 0)
			{
				ok = false;
				break;
			}
			total += got;
			if (got < 1024)
				break;
		}
		if (!ok)
		{
			IfNoConnectionTerminate();
			return;
		}
		if (total > 0)
		{
			if (localFile)
			{
				if (fwrite(buffer.data(), 1, (size_t)total, localFile) != (size_t)total)
				{
					DownloadFailure();
					return;
				}
				fileByteCount += (unsigned int)total;
			}
			progressBuffered += total;
			ftpProgress = progressFileSize > 0 ? (int)((100.0 / progressFileSize) * progressBuffered) : 1;
		}
		else
		{
			// complete
			FinishTransfer(download);
			download = noSocket;
			ftpProgress = -1;
			if (localFile)
			{
				fclose(localFile);
				localFile = nullptr;
				fileByteCount = 0;
			}
		}
		if (ftpProgress >= 0)
		{
			if (fileByteCount == lastFileByteCount)
			{
				if (Now() - lastProgressTime > 10000) // no change in over 10 seconds
				{
					DownloadFailure();
					IfNoConnectionTerminate();
				}
			}
			else
			{
				lastFileByteCount = fileByteCount;
				lastProgressTime = Now();
			}
		}
	}

	bool GetFile(const std::string& ftpFile, const std::string& local, int optionalFileSize)
	{
		if (optionalFileSize == 0)
		{
			Socket data = StartTransfer('I', "RETR " + ftpFile);
			if (data == noSocket)
			{
				ReportError();
				return false;
			}
			FILE* file = fopen(local.c_str(), "wb");
			bool ok = file != nullptr;
			char buffer[16384];
			int got = 0;
			while (ok && (got = ReadData(data, buffer, sizeof(buffer))) > 0)
				ok = fwrite(buffer, 1, (size_t)got, file) == (size_t)got;
			ok = ok && got == 0;
			ok = FinishTransfer(data) && ok;
			if (file)
				fclose(file);
			if (!ok)
				ReportError();
			return ok;
		}
		// the file's size from the listing
		if (FindFirst())
			for (;;)
			{
#if defined(_WIN32)
				if (_stricmp(ftpFileName.c_str(), ftpFile.c_str()) == 0)
#else
				if (strcasecmp(ftpFileName.c_str(), ftpFile.c_str()) == 0)
#endif
				{
					optionalFileSize = ftpFileSize;
					break;
				}
				if (!FindNext())
					break;
			}
		if (findOpen)
		{
			CloseFind();
			ftpFileType = -1;
			IfNoConnectionTerminate();
		}
		DownloadFailure(); // one download at a time
		download = StartTransfer('I', "RETR " + ftpFile);
		if (download == noSocket)
		{
			ReportError();
			IfNoConnectionTerminate();
			return false;
		}
		localFile = fopen(local.c_str(), "wb");
		storedLocalFile = local;
		fileByteCount = 0;
		if (localFile == nullptr)
		{
			DownloadFailure();
			return false;
		}
		ftpProgress = 0;
		lastProgressTime = Now();
		progressBuffered = 0;
		progressFileSize = optionalFileSize;
		return true;
	}

	bool PutFile(const std::string& local)
	{
		FILE* file = fopen(local.c_str(), "rb");
		if (file == nullptr)
		{
			ReportError("cannot open " + local);
			return false;
		}
		std::string name = std::filesystem::u8path(local).filename().u8string();
		Socket data = StartTransfer('I', "STOR " + name);
		bool ok = data != noSocket;
		char buffer[16384];
		size_t got;
		while (ok && (got = fread(buffer, 1, sizeof(buffer), file)) > 0)
			ok = dgksock::SendAll(data, buffer, (int)got, dataTimeoutMs);
		fclose(file);
		if (data != noSocket)
			ok = FinishTransfer(data) && ok;
		if (!ok)
			ReportError();
		return ok;
	}

	// DBPro's FTP_Reset
	void Reset()
	{
		ftpFileName.clear();
		storedLocalFile.clear();
		fileByteCount = 0;
		ftpFileType = -1;
		ftpFileSize = 0;
		ftpProgress = -1;
		lastProgressTime = Now();
		ftpStatus = 0;
		ftpCommandFailed = 0;
		ftpLastError.clear();
	}

	void Disconnect()
	{
		DownloadFailure();
		CloseFind();
		if (control != noSocket)
		{
			std::string quit = "QUIT\r\n";
			dgksock::SendAll(control, quit.data(), (int)quit.size(), 1000);
			ReadReply(1000);
			CloseControl();
		}
		Reset();
	}

	bool Connect(const char* url, const char* username, const char* password)
	{
		if (control != noSocket)
			return false; // DBPro connects only when disconnected
		ftpStatus = 0;
		lastReply.clear();
		std::string host = url ? url : "";
		if (host.compare(0, 6, "ftp://") == 0)
			host.erase(0, 6);
		host = host.substr(0, host.find('/'));
		int port = 21;
		size_t colon = host.rfind(':');
		if (colon != std::string::npos)
		{
			port = atoi(host.c_str() + colon + 1);
			host.resize(colon);
		}
		serverAddress = dgksock::Resolve(host);
		control = serverAddress.empty() ? noSocket : dgksock::TcpConnect(serverAddress, port, dataTimeoutMs);
		if (control == noSocket)
		{
			ReportError("cannot connect to " + host);
			return false;
		}
		int code = ReadReply();
		while (code / 100 == 1)
			code = ReadReply();
		if (code / 100 == 2)
		{
			std::string user = username && *username ? username : "anonymous";
			code = Command("USER " + user);
			if (code == 331 || code == 332)
				code = Command(std::string("PASS ") + (password ? password : ""));
		}
		if (code / 100 != 2)
		{
			ReportError("cannot connect to " + host);
			CloseControl();
			return false;
		}
		ftpStatus = 1;
		return true;
	}

	char* ReturnString(const std::string& text)
	{
		returnString = text;
		return (char*)returnString.c_str();
	}
}

void dbFTPConnect(const char* szString, const char* szString2, const char* szString3)
{
	if (!Connect(szString, szString2, szString3))
		Warn("FTP connection failed");
}

void dbFTPConnect(const char* szString, const char* szString2, const char* szString3, int iUseWindow)
{
	(void)iUseWindow; // minimised a full screen window while dialling up
	dbFTPConnect(szString, szString2, szString3);
}

void dbFTPDisconnect(void) { Disconnect(); }
void dbFTPDisconnect(int iFlag) { (void)iFlag; Disconnect(); } // the flag hung up a dial-up connection

void dbFTPSetDir(const char* szString)
{
	if (Command(std::string("CWD ") + (szString ? szString : "")) / 100 == 2)
		return;
	ReportError();
	IfNoConnectionTerminate();
	Warn("FTP path cannot be found");
}

void dbFTPPutFile(const char* szString)
{
	if (!PutFile(szString ? szString : ""))
		Warn("FTP cannot put file");
}

void dbFTPGetFile(const char* szString, const char* szString2)
{
	if (!GetFile(szString ? szString : "", szString2 ? szString2 : "", 0))
		Warn("FTP cannot get file");
}

// A flag other than 0 downloads in steps (FTP PROCEED until GET FTP PROGRESS is -1)
void dbFTPGetFile(const char* szString, const char* szString2, int iFlag)
{
	if (!GetFile(szString ? szString : "", szString2 ? szString2 : "", iFlag))
		Warn("FTP cannot get file");
}

void dbFTPDeleteFile(const char* szString)
{
	if (Command(std::string("DELE ") + (szString ? szString : "")) / 100 != 2)
		Warn("FTP cannot delete file");
}

void dbFTPFindFirst(void) { FindFirst(); }
void dbFTPFindNext(void) { FindNext(); }
void dbFTPTerminate(void) { DownloadFailure(); }
void dbFTPProceed(void) { ControlDownload(0); }

char* dbGetFTPError(void) { return ReturnString(ftpLastError); }

char* dbGetFTPDir(void)
{
	std::string dir;
	if (download == noSocket && Command("PWD") == 257)
	{
		size_t open = lastReply.find('"');
		for (size_t i = open == std::string::npos ? lastReply.size() : open + 1; i < lastReply.size(); i++)
		{
			if (lastReply[i] == '"')
			{
				if (i + 1 < lastReply.size() && lastReply[i + 1] == '"')
					i++; // "" stands for a quote
				else
					break;
			}
			dir += lastReply[i];
		}
	}
	return ReturnString(dir);
}

char* dbGetFTPFileName(void) { return ReturnString(ftpFileName); }
int dbGetFTPFileType(void) { return ftpFileType; }
int dbGetFTPFileSize(void) { return ftpFileSize; }
int dbGetFTPProgress(void) { return ftpProgress; }
int dbGetFTPStatus(void) { return ftpStatus; }

int dbGetFTPFailure(void)
{
	int state = ftpCommandFailed;
	ftpCommandFailed = 0;
	return state;
}
