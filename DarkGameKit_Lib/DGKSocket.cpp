// Implementation of DGKSocket.h. Must not include raylib.h (windows.h declares conflicting names).
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
using socklen = int;
#define DGK_POLL WSAPoll
#define DGK_CLOSE closesocket
static bool LastWouldBlock() { int e = WSAGetLastError(); return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS; }
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
using socklen = socklen_t;
#define DGK_POLL poll
#define DGK_CLOSE close
static bool LastWouldBlock() { return errno == EWOULDBLOCK || errno == EAGAIN || errno == EINPROGRESS; }
#endif

#include <chrono>
#include <cstring>

#include "DGKSocket.h"

namespace dgksock
{
	namespace
	{
#if defined(_WIN32)
		using Native = SOCKET;
		Native N(Socket s) { return (Native)s; }
		bool Bad(Native s) { return s == INVALID_SOCKET; }
#else
		using Native = int;
		Native N(Socket s) { return (Native)s; }
		bool Bad(Native s) { return s < 0; }
#endif

		bool ToAddress(const std::string& address, int port, sockaddr_in& out)
		{
			std::string ip = Resolve(address);
			if (ip.empty())
				return false;
			memset(&out, 0, sizeof(out));
			out.sin_family = AF_INET;
			out.sin_port = htons((unsigned short)port);
			return inet_pton(AF_INET, ip.c_str(), &out.sin_addr) == 1;
		}

		std::string ToString(const sockaddr_in& address)
		{
			char text[INET_ADDRSTRLEN] = {};
			inet_ntop(AF_INET, (void*)&address.sin_addr, text, sizeof(text));
			return text;
		}

		long long Now()
		{
			return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
		}
	}

	bool Startup()
	{
#if defined(_WIN32)
		static int state = 0; // 0 not tried, 1 working, 2 failed
		if (state == 0)
		{
			WSADATA data;
			state = WSAStartup(MAKEWORD(2, 2), &data) == 0 ? 1 : 2;
		}
		return state == 1;
#else
		return true;
#endif
	}

	std::string Resolve(const std::string& host)
	{
		if (!Startup() || host.empty())
			return "";
		in_addr direct;
		if (inet_pton(AF_INET, host.c_str(), &direct) == 1)
			return host;
		addrinfo hints = {};
		hints.ai_family = AF_INET;
		addrinfo* result = nullptr;
		if (getaddrinfo(host.c_str(), nullptr, &hints, &result) != 0 || result == nullptr)
			return "";
		std::string ip = ToString(*(sockaddr_in*)result->ai_addr);
		freeaddrinfo(result);
		return ip;
	}

	std::string LocalAddress()
	{
		// the address a UDP socket would send from (nothing is sent)
		if (!Startup())
			return "127.0.0.1";
		Native s = socket(AF_INET, SOCK_DGRAM, 0);
		if (Bad(s))
			return "127.0.0.1";
		sockaddr_in to = {};
		to.sin_family = AF_INET;
		to.sin_port = htons(53);
		inet_pton(AF_INET, "8.8.8.8", &to.sin_addr);
		std::string result = "127.0.0.1";
		if (connect(s, (sockaddr*)&to, sizeof(to)) == 0)
		{
			sockaddr_in local = {};
			socklen length = sizeof(local);
			if (getsockname(s, (sockaddr*)&local, &length) == 0 && local.sin_addr.s_addr != 0)
				result = ToString(local);
		}
		DGK_CLOSE(s);
		return result;
	}

	Socket TcpListen(int port, int* boundPort, bool reuse)
	{
		if (!Startup())
			return invalid;
		Native s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		if (Bad(s))
			return invalid;
#if !defined(_WIN32)
		reuse = true; // lets a port be listened on again right after a game closed (TIME_WAIT)
#endif
		if (reuse)
		{
			int on = 1;
			setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&on, sizeof(on));
		}
		sockaddr_in address = {};
		address.sin_family = AF_INET;
		address.sin_port = htons((unsigned short)port);
		address.sin_addr.s_addr = htonl(INADDR_ANY);
		if (bind(s, (sockaddr*)&address, sizeof(address)) != 0 || listen(s, 16) != 0)
		{
			DGK_CLOSE(s);
			return invalid;
		}
		if (boundPort)
			SocketAddress((Socket)s, boundPort);
		SetBlocking((Socket)s, false);
		return (Socket)s;
	}

	Socket TcpConnect(const std::string& host, int port, int timeoutMs)
	{
		sockaddr_in address;
		if (!Startup() || !ToAddress(host, port, address))
			return invalid;
		Native s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		if (Bad(s))
			return invalid;
		SetBlocking((Socket)s, false);
		if (connect(s, (sockaddr*)&address, sizeof(address)) != 0 && !LastWouldBlock())
		{
			DGK_CLOSE(s);
			return invalid;
		}
		std::vector<Socket> writable;
		if (!Wait({}, { (Socket)s }, timeoutMs, nullptr, &writable) || writable.empty())
		{
			DGK_CLOSE(s);
			return invalid;
		}
		int error = 0;
		socklen length = sizeof(error);
		if (getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&error, &length) != 0 || error != 0)
		{
			DGK_CLOSE(s);
			return invalid;
		}
		int on = 1;
		setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&on, sizeof(on));
		SetBlocking((Socket)s, true);
		return (Socket)s;
	}

	Socket Accept(Socket listener, std::string* peerAddress)
	{
		sockaddr_in address = {};
		socklen length = sizeof(address);
		Native s = accept(N(listener), (sockaddr*)&address, &length);
		if (Bad(s))
			return invalid;
		if (peerAddress)
			*peerAddress = ToString(address);
		int on = 1;
		setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&on, sizeof(on));
		SetBlocking((Socket)s, true); // an accepted socket may inherit non-blocking mode
		return (Socket)s;
	}

	std::string PeerAddress(Socket s)
	{
		sockaddr_in address = {};
		socklen length = sizeof(address);
		if (getpeername(N(s), (sockaddr*)&address, &length) != 0)
			return "";
		return ToString(address);
	}

	std::string SocketAddress(Socket s, int* port)
	{
		sockaddr_in address = {};
		socklen length = sizeof(address);
		if (getsockname(N(s), (sockaddr*)&address, &length) != 0)
			return "";
		if (port)
			*port = ntohs(address.sin_port);
		return ToString(address);
	}

	Socket UdpOpen(int port, bool reuse)
	{
		if (!Startup())
			return invalid;
		Native s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
		if (Bad(s))
			return invalid;
		int on = 1;
		setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char*)&on, sizeof(on));
		if (reuse)
		{
			setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&on, sizeof(on));
#if defined(SO_REUSEPORT)
			setsockopt(s, SOL_SOCKET, SO_REUSEPORT, (const char*)&on, sizeof(on));
#endif
		}
		sockaddr_in address = {};
		address.sin_family = AF_INET;
		address.sin_port = htons((unsigned short)port);
		address.sin_addr.s_addr = htonl(INADDR_ANY);
		if (bind(s, (sockaddr*)&address, sizeof(address)) != 0)
		{
			DGK_CLOSE(s);
			return invalid;
		}
		SetBlocking((Socket)s, false);
		return (Socket)s;
	}

	bool UdpSend(Socket s, const std::string& address, int port, const void* data, int size)
	{
		sockaddr_in to;
		if (address == "255.255.255.255")
		{
			memset(&to, 0, sizeof(to));
			to.sin_family = AF_INET;
			to.sin_port = htons((unsigned short)port);
			to.sin_addr.s_addr = htonl(INADDR_BROADCAST);
		}
		else if (!ToAddress(address, port, to))
			return false;
		return sendto(N(s), (const char*)data, size, 0, (sockaddr*)&to, sizeof(to)) == size;
	}

	int UdpRecv(Socket s, void* buffer, int size, std::string* fromAddress, int* fromPort)
	{
		sockaddr_in from = {};
		socklen length = sizeof(from);
		int n = (int)recvfrom(N(s), (char*)buffer, size, 0, (sockaddr*)&from, &length);
		if (n < 0)
			return wouldBlock; // also for errors such as ICMP port unreachable: the datagram is gone
		if (fromAddress)
			*fromAddress = ToString(from);
		if (fromPort)
			*fromPort = ntohs(from.sin_port);
		return n;
	}

	void SetBlocking(Socket s, bool blocking)
	{
#if defined(_WIN32)
		u_long mode = blocking ? 0 : 1;
		ioctlsocket(N(s), FIONBIO, &mode);
#else
		int flags = fcntl(N(s), F_GETFL, 0);
		fcntl(N(s), F_SETFL, blocking ? (flags & ~O_NONBLOCK) : (flags | O_NONBLOCK));
#endif
	}

	int Send(Socket s, const void* data, int size)
	{
#if defined(MSG_NOSIGNAL)
		int n = (int)send(N(s), (const char*)data, size, MSG_NOSIGNAL);
#else
		int n = (int)send(N(s), (const char*)data, size, 0);
#endif
		if (n < 0)
			return LastWouldBlock() ? wouldBlock : failed;
		return n;
	}

	int Recv(Socket s, void* buffer, int size)
	{
		int n = (int)recv(N(s), (char*)buffer, size, 0);
		if (n < 0)
			return LastWouldBlock() ? wouldBlock : failed;
		return n;
	}

	bool SendAll(Socket s, const void* data, int size, int timeoutMs)
	{
		const char* p = (const char*)data;
		long long end = Now() + timeoutMs;
		while (size > 0)
		{
			int n = Send(s, p, size);
			if (n == failed)
				return false;
			if (n == wouldBlock || n == 0)
			{
				long long left = end - Now();
				std::vector<Socket> writable;
				if (left <= 0 || !Wait({}, { s }, (int)left, nullptr, &writable) || writable.empty())
					return false;
				continue;
			}
			p += n;
			size -= n;
		}
		return true;
	}

	bool Wait(const std::vector<Socket>& read, const std::vector<Socket>& write, int timeoutMs,
		std::vector<Socket>* readable, std::vector<Socket>* writable)
	{
#if defined(_WIN32)
		std::vector<WSAPOLLFD> fds;
#else
		std::vector<pollfd> fds;
#endif
		for (Socket s : read)
		{
			fds.push_back({});
			fds.back().fd = N(s);
			fds.back().events = POLLIN;
		}
		for (Socket s : write)
		{
			fds.push_back({});
			fds.back().fd = N(s);
			fds.back().events = POLLOUT;
		}
		if (readable) readable->clear();
		if (writable) writable->clear();
		if (fds.empty())
			return false;
		int n = DGK_POLL(fds.data(), (unsigned long)fds.size(), timeoutMs);
		if (n <= 0)
			return false;
		for (size_t i = 0; i < fds.size(); i++)
		{
			if (fds[i].revents == 0)
				continue;
			bool isRead = i < read.size();
			// errors and hang-ups count as ready: the next call reports them
			if (isRead && readable && (fds[i].revents & (POLLIN | POLLERR | POLLHUP)))
				readable->push_back(read[i]);
			if (!isRead && writable && (fds[i].revents & (POLLOUT | POLLERR | POLLHUP)))
				writable->push_back(write[i - read.size()]);
		}
		return true;
	}

	void Close(Socket s)
	{
		if (s != invalid)
			DGK_CLOSE(N(s));
	}
}
