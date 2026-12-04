#pragma once
// Minimal TCP/UDP sockets for the multiplayer and FTP commands (Winsock on Windows, BSD
// sockets elsewhere). Implemented in DGKSocket.cpp, which does not include raylib.h.

#include <cstdint>
#include <string>
#include <vector>

namespace dgksock
{
	using Socket = intptr_t;
	constexpr Socket invalid = -1;

	// results of Recv
	constexpr int wouldBlock = -1;
	constexpr int failed = -2;

	bool Startup(); // once per program; true when sockets work

	// Resolves a host name or dotted address to a dotted IPv4 address ("" when unknown)
	std::string Resolve(const std::string& host);
	std::string LocalAddress(); // this machine's main IPv4 address (127.0.0.1 when unknown)

	Socket TcpListen(int port, int* boundPort, bool reuse = false); // port 0: any free port
	Socket TcpConnect(const std::string& host, int port, int timeoutMs);
	Socket Accept(Socket listener, std::string* peerAddress);
	std::string PeerAddress(Socket s);
	std::string SocketAddress(Socket s, int* port); // the local end

	Socket UdpOpen(int port, bool reuse); // port 0: any; broadcasts allowed
	bool UdpSend(Socket s, const std::string& address, int port, const void* data, int size);
	int UdpRecv(Socket s, void* buffer, int size, std::string* fromAddress, int* fromPort); // wouldBlock when none

	void SetBlocking(Socket s, bool blocking);
	int Send(Socket s, const void* data, int size); // bytes sent, wouldBlock or failed
	int Recv(Socket s, void* buffer, int size);     // bytes, 0 when closed, wouldBlock or failed
	bool SendAll(Socket s, const void* data, int size, int timeoutMs); // for blocking sockets too

	// Waits until one of the sockets can be read (or written, for those in write); false on timeout
	bool Wait(const std::vector<Socket>& read, const std::vector<Socket>& write, int timeoutMs,
		std::vector<Socket>* readable, std::vector<Socket>* writable);

	void Close(Socket s);
}
