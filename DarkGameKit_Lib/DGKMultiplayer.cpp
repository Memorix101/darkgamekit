// Multiplayer commands, following DBPro's CMultiplayerC.cpp: the session state, the player
// number database (player numbers 1..255 stand for the network's unique player ids), the
// message format (int type, DWORD size, data: 1 integer, 2 float, 3 string with its NUL,
// 4 memblock, 5 image, 6 bitmap, 7 sound, 8 mesh, the media sent in memblock form) and the
// system notices (player created/destroyed, session lost, now hosting).
//
// DBPro sent through DirectPlay, whose wrapper (CNetwork) is not part of its sources, so the
// network below is DarkGameKit's own, over TCP/IP: the one connection is "Internet TCP/IP
// Connection For DirectPlay"; an empty address finds the sessions on the local network by
// UDP broadcast, an address (a name or IP, optionally with ":port") asks that computer.
// The host listens on DirectPlay's port 47624. Every message travels through the host,
// which forwards it; messages are always delivered (TCP), guaranteed or not. Game flag 1
// (the default) passes hosting to the oldest remaining player's computer when the host
// leaves (that computer's NET GAME NOW HOSTING returns 1); flag 2 makes a client/server
// game, where clients see and reach only the host's players; with neither, the game is lost
// when the host leaves. DarkGameKit programs talk only to DarkGameKit programs.

#include "DGKMultiplayer.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <thread>

#include "DGKBasic3D.h"
#include "DGKBitmap.h"
#include "DGKImage.h"
#include "DGKMemblock.h"
#include "DGKSocket.h"
#include "DGKSound.h"

namespace
{
	using dgksock::Socket;
	constexpr Socket noSocket = dgksock::invalid;

	constexpr int dpPort = 47624;           // DirectPlay's TCP/IP port
	constexpr uint32_t protocolVersion = 1;
	const char queryMagic[4] = { 'D', 'G', 'K', 'Q' };
	const char infoMagic[4] = { 'D', 'G', 'K', 'I' };
	const char* const connectionNames[] = { "Internet TCP/IP Connection For DirectPlay" };
	constexpr int connectionCount = 1;
	constexpr uint32_t sessionMigrateHost = 1, sessionClientServer = 2;
	constexpr int findMs = 500;             // how long a search waits for answers
	constexpr int resumeMs = 5000;          // how long a new host waits for the others to reconnect

	enum Kind : uint8_t
	{
		kQuery = 1, kInfo, kHello, kWelcome, kReject, kPlayerAdd, kPlayerRemove,
		kMachineAdd, kMachineRemove, kCreatePlayer, kCreated, kDestroyPlayer, kData
	};

	void Warn(const char* text) { std::cerr << "DarkGameKit: " << text << "\n"; }

	long long Now()
	{
		return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}

	// ---------------------------------------------------------------------------
	// wire format: frames of u32 length (of what follows), u8 kind, payload (little endian)
	// ---------------------------------------------------------------------------
	struct Writer
	{
		std::vector<uint8_t> b;
		Writer& U32(uint32_t v) { for (int i = 0; i < 4; i++) b.push_back((uint8_t)(v >> (i * 8))); return *this; }
		Writer& Str(const std::string& s) { U32((uint32_t)s.size()); b.insert(b.end(), s.begin(), s.end()); return *this; }
		Writer& Blob(const std::vector<uint8_t>& v) { U32((uint32_t)v.size()); b.insert(b.end(), v.begin(), v.end()); return *this; }
	};

	struct Reader
	{
		const uint8_t* p;
		size_t n, at = 0;
		bool ok = true;
		Reader(const uint8_t* data, size_t size) : p(data), n(size) {}
		uint32_t U32()
		{
			if (at + 4 > n) { ok = false; return 0; }
			uint32_t v = (uint32_t)p[at] | (uint32_t)p[at + 1] << 8 | (uint32_t)p[at + 2] << 16 | (uint32_t)p[at + 3] << 24;
			at += 4;
			return v;
		}
		std::string Str()
		{
			uint32_t length = U32();
			if (!ok || at + length > n) { ok = false; return ""; }
			std::string s((const char*)p + at, length);
			at += length;
			return s;
		}
		std::vector<uint8_t> Blob()
		{
			uint32_t length = U32();
			if (!ok || at + length > n) { ok = false; return {}; }
			std::vector<uint8_t> v(p + at, p + at + length);
			at += length;
			return v;
		}
	};

	std::vector<uint8_t> Frame(Kind kind, const Writer& w)
	{
		Writer f;
		f.U32((uint32_t)(1 + w.b.size()));
		f.b.push_back((uint8_t)kind);
		f.b.insert(f.b.end(), w.b.begin(), w.b.end());
		return f.b;
	}

	// ---------------------------------------------------------------------------
	// network state
	// ---------------------------------------------------------------------------
	struct Player { uint32_t dpid; uint32_t machine; std::string name; };
	struct Machine { uint32_t id; std::string address; int port; };
	struct Packet { uint32_t from, to; std::vector<uint8_t> message; };
	enum SystemKind { sysCreated, sysDestroyed, sysLost, sysHost };
	struct SystemMessage { SystemKind kind; uint32_t dpid; };

	struct Session
	{
		std::string name, address;
		int port = dpPort, players = 0, maxPlayers = 0;
		uint32_t flags = 0;
		uint64_t id = 0;
	};

	struct Conn
	{
		Socket socket = noSocket;
		std::string address;
		std::vector<uint8_t> in, out;
		size_t outAt = 0;
		uint32_t machine = 0;
		bool closeAfterFlush = false, dead = false;
		std::vector<uint8_t> pendingHello; // a reconnect that came before this computer took over
	};

	struct Net
	{
		std::mutex mutex;
		std::condition_variable replied;
		std::thread worker;
		std::atomic<bool> running{ false };

		bool host = false, lost = false, giveUp = false;
		std::string gameName;
		int maxPlayers = 0;
		uint32_t flags = 0;
		uint64_t sessionId = 0;
		uint32_t myMachine = 0, hostMachine = 0, localPlayer = 0, hostPlayer = 0;
		uint32_t nextDpid = 1000, nextMachine = 1;
		std::vector<Player> players;
		std::vector<Machine> machines;
		std::vector<Socket> listeners;
		Socket udp = noSocket;
		int listenPort = 0;
		std::vector<std::unique_ptr<Conn>> conns;
		Conn* hostConn = nullptr;
		std::deque<Packet> queue;
		std::deque<SystemMessage> system;
		std::map<uint32_t, uint32_t> createdReplies;
		uint32_t nextToken = 1;
		long long resumeDeadline = 0;
		std::vector<uint32_t> awaiting;
	};

	Player* FindPlayer(Net& n, uint32_t dpid)
	{
		for (Player& p : n.players) if (p.dpid == dpid) return &p;
		return nullptr;
	}

	Machine* FindMachine(Net& n, uint32_t id)
	{
		for (Machine& m : n.machines) if (m.id == id) return &m;
		return nullptr;
	}

	Conn* ConnOf(Net& n, uint32_t machine)
	{
		for (auto& c : n.conns) if (c->machine == machine && !c->dead) return c.get();
		return nullptr;
	}

	void Flush(Conn* c)
	{
		while (c->outAt < c->out.size())
		{
			int sent = dgksock::Send(c->socket, c->out.data() + c->outAt, (int)std::min<size_t>(c->out.size() - c->outAt, 1 << 20));
			if (sent == dgksock::wouldBlock)
				break;
			if (sent <= 0)
			{
				c->dead = true;
				break;
			}
			c->outAt += (size_t)sent;
		}
		if (c->outAt == c->out.size())
		{
			c->out.clear();
			c->outAt = 0;
		}
	}

	void Queue(Conn* c, const std::vector<uint8_t>& frame)
	{
		if (c == nullptr || c->dead)
			return;
		c->out.insert(c->out.end(), frame.begin(), frame.end());
		Flush(c);
	}

	// client/server games: clients only see the host's players and their own
	bool Visible(Net& n, const Player& p, uint32_t machine)
	{
		return !(n.flags & sessionClientServer) || p.machine == n.hostMachine || p.machine == machine;
	}

	Writer InfoWriter(Net& n)
	{
		Writer w;
		w.Str(n.gameName).U32((uint32_t)n.players.size()).U32((uint32_t)n.maxPlayers).U32(n.flags).U32((uint32_t)n.listenPort);
		w.U32((uint32_t)n.sessionId).U32((uint32_t)(n.sessionId >> 32));
		return w;
	}

	bool ReadInfo(Reader& r, Session& s)
	{
		s.name = r.Str();
		s.players = (int)r.U32();
		s.maxPlayers = (int)r.U32();
		s.flags = r.U32();
		s.port = (int)r.U32();
		uint64_t low = r.U32();
		s.id = low | (uint64_t)r.U32() << 32;
		return r.ok;
	}

	std::vector<uint8_t> PlayerAddFrame(const Player& p) { Writer w; w.U32(p.dpid).U32(p.machine).Str(p.name); return Frame(kPlayerAdd, w); }
	std::vector<uint8_t> PlayerRemoveFrame(uint32_t dpid) { Writer w; w.U32(dpid); return Frame(kPlayerRemove, w); }
	std::vector<uint8_t> DataFrame(uint32_t from, uint32_t to, const std::vector<uint8_t>& message) { Writer w; w.U32(from).U32(to).Blob(message); return Frame(kData, w); }

	std::vector<uint8_t> WelcomeFrame(Net& n, uint32_t machine, uint32_t dpid)
	{
		Writer w;
		w.U32(machine).U32(dpid).Str(n.gameName).U32((uint32_t)n.maxPlayers).U32(n.flags);
		w.U32((uint32_t)n.sessionId).U32((uint32_t)(n.sessionId >> 32)).U32(n.hostMachine).U32(n.hostPlayer);
		w.U32((uint32_t)n.machines.size());
		for (const Machine& m : n.machines) w.U32(m.id).Str(m.address).U32((uint32_t)m.port);
		uint32_t count = 0;
		for (const Player& p : n.players) if (Visible(n, p, machine)) count++;
		w.U32(count);
		for (const Player& p : n.players) if (Visible(n, p, machine)) w.U32(p.dpid).U32(p.machine).Str(p.name);
		return Frame(kWelcome, w);
	}

	// Reads a welcome; on a reconnect after the host left, the differences become system notices
	bool ApplyWelcome(Net& n, Reader& r, bool reconnect)
	{
		uint32_t machine = r.U32(), dpid = r.U32();
		std::string name = r.Str();
		int maxPlayers = (int)r.U32();
		uint32_t flags = r.U32();
		uint64_t low = r.U32();
		uint64_t id = low | (uint64_t)r.U32() << 32;
		uint32_t hostMachine = r.U32(), hostPlayer = r.U32();
		uint32_t machineCount = r.U32();
		std::vector<Machine> machines;
		for (uint32_t i = 0; i < machineCount && r.ok; i++)
		{
			Machine m;
			m.id = r.U32();
			m.address = r.Str();
			m.port = (int)r.U32();
			machines.push_back(m);
		}
		uint32_t count = r.U32();
		std::vector<Player> players;
		for (uint32_t i = 0; i < count && r.ok; i++)
		{
			Player p;
			p.dpid = r.U32();
			p.machine = r.U32();
			p.name = r.Str();
			players.push_back(p);
		}
		if (!r.ok)
			return false;
		if (!reconnect)
		{
			n.myMachine = machine;
			n.localPlayer = dpid;
		}
		else
		{
			for (const Player& p : n.players)
				if (p.machine != n.myMachine && std::none_of(players.begin(), players.end(), [&](const Player& q) { return q.dpid == p.dpid; }))
					n.system.push_back({ sysDestroyed, p.dpid });
			for (const Player& p : players)
				if (p.machine != n.myMachine && FindPlayer(n, p.dpid) == nullptr)
					n.system.push_back({ sysCreated, p.dpid });
		}
		n.gameName = name;
		n.maxPlayers = maxPlayers;
		n.flags = flags;
		n.sessionId = id;
		n.hostMachine = hostMachine;
		n.hostPlayer = hostPlayer;
		n.machines = machines;
		n.players = players;
		return true;
	}

	// ---------------------------------------------------------------------------
	// delivery
	// ---------------------------------------------------------------------------
	void LocalDeliver(Net& n, uint32_t from, uint32_t to, const std::vector<uint8_t>& message)
	{
		if (to != 0)
		{
			if (Player* p = FindPlayer(n, to); p && p->machine == n.myMachine)
				n.queue.push_back({ from, to, message });
			return;
		}
		for (const Player& p : n.players) // everyone but the sender, one copy per player
			if (p.machine == n.myMachine && p.dpid != from)
				n.queue.push_back({ from, p.dpid, message });
	}

	// The host forwards a message from a player on the origin computer
	bool Route(Net& n, uint32_t from, uint32_t to, const std::vector<uint8_t>& message, uint32_t origin)
	{
		bool fromClient = origin != n.myMachine;
		bool clientServer = (n.flags & sessionClientServer) != 0;
		if (to == 0)
		{
			LocalDeliver(n, from, 0, message);
			if (fromClient && clientServer)
				return true;
			for (auto& c : n.conns)
				if (c->machine != 0 && c->machine != origin && !c->dead && FindMachine(n, c->machine))
					Queue(c.get(), DataFrame(from, 0, message));
			return true;
		}
		Player* p = FindPlayer(n, to);
		if (p == nullptr)
			return false;
		if (p->machine == n.myMachine)
		{
			LocalDeliver(n, from, to, message);
			return true;
		}
		if (fromClient && clientServer)
			return false;
		Conn* c = ConnOf(n, p->machine);
		if (c == nullptr)
			return false;
		Queue(c, DataFrame(from, to, message));
		return true;
	}

	bool SendData(Net& n, uint32_t to, const std::vector<uint8_t>& message)
	{
		if (n.lost)
			return false;
		uint32_t from = n.localPlayer;
		if (n.host)
			return Route(n, from, to, message, n.myMachine);
		if (n.hostConn == nullptr)
			return false;
		if (to == 0)
		{
			LocalDeliver(n, from, 0, message);
			Queue(n.hostConn, DataFrame(from, 0, message));
			return true;
		}
		Player* p = FindPlayer(n, to);
		if (p == nullptr)
			return false;
		if (p->machine == n.myMachine)
			LocalDeliver(n, from, to, message);
		else
			Queue(n.hostConn, DataFrame(from, to, message));
		return true;
	}

	// ---------------------------------------------------------------------------
	// host side
	// ---------------------------------------------------------------------------
	uint32_t HostAddPlayer(Net& n, const std::string& name, uint32_t machine, uint32_t skipMachine)
	{
		Player p{ n.nextDpid++, machine, name };
		n.players.push_back(p);
		for (auto& c : n.conns)
			if (c->machine != 0 && c->machine != skipMachine && Visible(n, p, c->machine))
				Queue(c.get(), PlayerAddFrame(p));
		if (machine != n.myMachine)
			n.system.push_back({ sysCreated, p.dpid });
		return p.dpid;
	}

	void HostRemovePlayer(Net& n, uint32_t dpid)
	{
		auto it = std::find_if(n.players.begin(), n.players.end(), [&](const Player& p) { return p.dpid == dpid; });
		if (it == n.players.end())
			return;
		uint32_t machine = it->machine;
		n.players.erase(it);
		for (auto& c : n.conns)
			if (c->machine != 0)
				Queue(c.get(), PlayerRemoveFrame(dpid));
		if (machine != n.myMachine)
			n.system.push_back({ sysDestroyed, dpid });
	}

	void HostDropMachine(Net& n, uint32_t id)
	{
		if (FindMachine(n, id) == nullptr)
			return;
		std::vector<uint32_t> gone;
		for (const Player& p : n.players) if (p.machine == id) gone.push_back(p.dpid);
		for (uint32_t dpid : gone) HostRemovePlayer(n, dpid);
		n.machines.erase(std::remove_if(n.machines.begin(), n.machines.end(), [&](const Machine& m) { return m.id == id; }), n.machines.end());
		Writer w;
		w.U32(id);
		for (auto& c : n.conns)
			if (c->machine == id)
				c->dead = true;
			else if (c->machine != 0)
				Queue(c.get(), Frame(kMachineRemove, w));
	}

	void Reject(Conn* c, uint32_t code)
	{
		Writer w;
		w.U32(code);
		Queue(c, Frame(kReject, w));
		c->closeAfterFlush = true;
	}

	void HandleHello(Net& n, Conn* c, Reader& r)
	{
		uint32_t version = r.U32();
		std::string name = r.Str();
		int listenPort = (int)r.U32();
		uint32_t resume = r.U32();
		if (!r.ok || version != protocolVersion)
			return Reject(c, 0);
		if (resume == 0)
		{
			if (n.lost || (int)n.players.size() >= n.maxPlayers)
				return Reject(c, 3);
			if (name.empty())
				return Reject(c, 2);
			uint32_t id = n.nextMachine++;
			c->machine = id;
			Machine m{ id, c->address, listenPort };
			n.machines.push_back(m);
			uint32_t dpid = n.nextDpid; // HostAddPlayer takes it
			Writer w;
			w.U32(m.id).Str(m.address).U32((uint32_t)m.port);
			for (auto& other : n.conns)
				if (other.get() != c && other->machine != 0)
					Queue(other.get(), Frame(kMachineAdd, w));
			HostAddPlayer(n, name, id, id);
			Queue(c, WelcomeFrame(n, id, dpid));
			return;
		}
		// a computer reconnecting after the host left
		Machine* m = FindMachine(n, resume);
		if (m == nullptr || ConnOf(n, resume) != nullptr)
			return Reject(c, 0);
		c->machine = resume;
		m->address = c->address;
		m->port = listenPort;
		n.awaiting.erase(std::remove(n.awaiting.begin(), n.awaiting.end(), resume), n.awaiting.end());
		Queue(c, WelcomeFrame(n, resume, 0));
	}

	void HandleHostFrame(Net& n, Conn* c, Kind kind, Reader& r)
	{
		switch (kind)
		{
		case kQuery:
			if (!n.host)
			{
				c->dead = true;
				break;
			}
			Queue(c, Frame(kInfo, InfoWriter(n)));
			c->closeAfterFlush = true;
			break;
		case kHello:
			if (!n.host) // the host has left and this computer takes over once it notices
				c->pendingHello.assign(r.p, r.p + r.n);
			else
				HandleHello(n, c, r);
			break;
		case kCreatePlayer:
		{
			uint32_t token = r.U32();
			std::string name = r.Str();
			if (!r.ok || c->machine == 0)
				break;
			uint32_t dpid = 0;
			if ((int)n.players.size() < n.maxPlayers && !name.empty())
				dpid = HostAddPlayer(n, name, c->machine, 0);
			Writer w;
			w.U32(token).U32(dpid);
			Queue(c, Frame(kCreated, w));
			break;
		}
		case kDestroyPlayer:
		{
			uint32_t dpid = r.U32();
			Player* p = FindPlayer(n, dpid);
			if (r.ok && p && p->machine == c->machine)
				HostRemovePlayer(n, dpid);
			break;
		}
		case kData:
		{
			uint32_t from = r.U32(), to = r.U32();
			std::vector<uint8_t> message = r.Blob();
			Player* p = FindPlayer(n, from);
			if (r.ok && p && p->machine == c->machine)
				Route(n, from, to, message, c->machine);
			break;
		}
		default:
			c->dead = true;
			break;
		}
	}

	void BecomeHost(Net& n)
	{
		n.host = true;
		n.hostMachine = n.myMachine;
		n.hostPlayer = n.localPlayer;
		n.system.push_back({ sysHost, 0 });
		int port = 0;
		Socket listener = dgksock::TcpListen(dpPort, &port);
		if (listener != noSocket)
			n.listeners.push_back(listener);
		if (n.udp == noSocket)
			n.udp = dgksock::UdpOpen(dpPort, true);
		for (const Player& p : n.players) n.nextDpid = std::max(n.nextDpid, p.dpid + 1);
		for (const Machine& m : n.machines) n.nextMachine = std::max(n.nextMachine, m.id + 1);
		n.awaiting.clear();
		for (const Machine& m : n.machines) if (m.id != n.myMachine) n.awaiting.push_back(m.id);
		n.resumeDeadline = Now() + resumeMs;
		for (auto& c : n.conns)
			if (!c->pendingHello.empty())
			{
				std::vector<uint8_t> hello = std::move(c->pendingHello);
				c->pendingHello.clear();
				Reader r(hello.data(), hello.size());
				HandleHello(n, c.get(), r);
			}
	}

	// ---------------------------------------------------------------------------
	// client side
	// ---------------------------------------------------------------------------
	void HandleClientFrame(Net& n, Kind kind, Reader& r)
	{
		switch (kind)
		{
		case kWelcome:
			ApplyWelcome(n, r, true);
			break;
		case kReject:
			n.giveUp = true;
			n.hostConn->dead = true;
			break;
		case kPlayerAdd:
		{
			Player p;
			p.dpid = r.U32();
			p.machine = r.U32();
			p.name = r.Str();
			if (r.ok && FindPlayer(n, p.dpid) == nullptr)
			{
				n.players.push_back(p);
				if (p.machine != n.myMachine)
					n.system.push_back({ sysCreated, p.dpid });
			}
			break;
		}
		case kPlayerRemove:
		{
			uint32_t dpid = r.U32();
			auto it = std::find_if(n.players.begin(), n.players.end(), [&](const Player& p) { return p.dpid == dpid; });
			if (r.ok && it != n.players.end())
			{
				uint32_t machine = it->machine;
				n.players.erase(it);
				if (machine != n.myMachine)
					n.system.push_back({ sysDestroyed, dpid });
			}
			break;
		}
		case kMachineAdd:
		{
			Machine m;
			m.id = r.U32();
			m.address = r.Str();
			m.port = (int)r.U32();
			if (r.ok && FindMachine(n, m.id) == nullptr)
				n.machines.push_back(m);
			break;
		}
		case kMachineRemove:
		{
			uint32_t id = r.U32();
			n.machines.erase(std::remove_if(n.machines.begin(), n.machines.end(), [&](const Machine& m) { return m.id == id; }), n.machines.end());
			break;
		}
		case kCreated:
		{
			uint32_t token = r.U32(), dpid = r.U32();
			if (r.ok)
				n.createdReplies[token] = dpid;
			break;
		}
		case kData:
		{
			uint32_t from = r.U32(), to = r.U32();
			std::vector<uint8_t> message = r.Blob();
			if (r.ok)
				LocalDeliver(n, from, to, message);
			break;
		}
		default:
			break;
		}
	}

	std::vector<uint8_t> HelloFrame(const std::string& name, int listenPort, uint32_t resume)
	{
		Writer w;
		w.U32(protocolVersion).Str(name).U32((uint32_t)listenPort).U32(resume);
		return Frame(kHello, w);
	}

	void SessionLost(Net& n)
	{
		if (!n.lost)
		{
			n.lost = true;
			n.system.push_back({ sysLost, 0 });
		}
	}

	// The connection to the host is gone: the oldest remaining computer takes over (when the
	// game passes hosting on), the others reconnect to it
	void HostLost(Net& n)
	{
		n.hostConn = nullptr;
		if (!(n.flags & sessionMigrateHost) || n.giveUp || n.lost)
			return SessionLost(n);
		uint32_t old = n.hostMachine;
		for (const Player& p : n.players)
			if (p.machine == old)
				n.system.push_back({ sysDestroyed, p.dpid });
		n.players.erase(std::remove_if(n.players.begin(), n.players.end(), [&](const Player& p) { return p.machine == old; }), n.players.end());
		n.machines.erase(std::remove_if(n.machines.begin(), n.machines.end(), [&](const Machine& m) { return m.id == old; }), n.machines.end());
		std::sort(n.machines.begin(), n.machines.end(), [](const Machine& a, const Machine& b) { return a.id < b.id; });
		for (const Machine& m : n.machines)
		{
			if (m.id == n.myMachine)
				return BecomeHost(n);
			Socket s = dgksock::TcpConnect(m.address, m.port, 2000);
			if (s == noSocket)
				continue;
			std::vector<uint8_t> hello = HelloFrame("", n.listenPort, n.myMachine);
			if (!dgksock::SendAll(s, hello.data(), (int)hello.size(), 2000))
			{
				dgksock::Close(s);
				continue;
			}
			dgksock::SetBlocking(s, false);
			auto c = std::make_unique<Conn>();
			c->socket = s;
			c->address = m.address;
			c->machine = m.id;
			n.hostConn = c.get();
			n.hostMachine = m.id;
			n.conns.push_back(std::move(c));
			return;
		}
		SessionLost(n);
	}

	// ---------------------------------------------------------------------------
	// the network thread
	// ---------------------------------------------------------------------------
	void ParseFrames(Net& n, Conn* c)
	{
		size_t at = 0;
		while (!c->dead && c->in.size() - at >= 5)
		{
			const uint8_t* p = c->in.data() + at;
			uint32_t length = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
			if (length == 0 || length > (1u << 30))
			{
				c->dead = true;
				break;
			}
			if (c->in.size() - at < 4 + (size_t)length)
				break;
			Reader r(p + 5, length - 1);
			if (c == n.hostConn)
				HandleClientFrame(n, (Kind)p[4], r);
			else
				HandleHostFrame(n, c, (Kind)p[4], r);
			at += 4 + (size_t)length;
		}
		c->in.erase(c->in.begin(), c->in.begin() + (ptrdiff_t)std::min(at, c->in.size()));
	}

	void AnswerQueries(Net& n)
	{
		uint8_t buffer[512];
		std::string from;
		int port = 0;
		while (dgksock::UdpRecv(n.udp, buffer, sizeof(buffer), &from, &port) >= 0)
		{
			if (!n.host || memcmp(buffer, queryMagic, 4) != 0)
				continue;
			Writer w;
			w.b.assign(infoMagic, infoMagic + 4);
			Writer info = InfoWriter(n);
			w.b.insert(w.b.end(), info.b.begin(), info.b.end());
			dgksock::UdpSend(n.udp, from, port, w.b.data(), (int)w.b.size());
		}
	}

	void Worker(Net* np)
	{
		Net& n = *np;
		std::vector<uint8_t> buffer(1 << 16);
		while (n.running)
		{
			std::vector<Socket> read, write;
			{
				std::lock_guard<std::mutex> lock(n.mutex);
				read = n.listeners;
				if (n.udp != noSocket)
					read.push_back(n.udp);
				for (auto& c : n.conns)
				{
					if (c->dead)
						continue;
					read.push_back(c->socket);
					if (c->outAt < c->out.size())
						write.push_back(c->socket);
				}
			}
			std::vector<Socket> readable, writable;
			if (read.empty() && write.empty())
				std::this_thread::sleep_for(std::chrono::milliseconds(10));
			else
				dgksock::Wait(read, write, 10, &readable, &writable);

			std::lock_guard<std::mutex> lock(n.mutex);
			for (Socket s : readable)
			{
				if (std::find(n.listeners.begin(), n.listeners.end(), s) != n.listeners.end())
				{
					std::string address;
					Socket accepted;
					while ((accepted = dgksock::Accept(s, &address)) != noSocket)
					{
						dgksock::SetBlocking(accepted, false);
						auto c = std::make_unique<Conn>();
						c->socket = accepted;
						c->address = address;
						n.conns.push_back(std::move(c));
					}
					continue;
				}
				if (s == n.udp)
				{
					AnswerQueries(n);
					continue;
				}
				for (size_t i = 0; i < n.conns.size(); i++)
				{
					Conn* c = n.conns[i].get();
					if (c->socket != s || c->dead)
						continue;
					for (;;)
					{
						int got = dgksock::Recv(s, buffer.data(), (int)buffer.size());
						if (got == dgksock::wouldBlock)
							break;
						if (got <= 0)
						{
							c->dead = true;
							break;
						}
						c->in.insert(c->in.end(), buffer.begin(), buffer.begin() + got);
					}
					ParseFrames(n, c); // also the frames that came with the closing
					break;
				}
			}
			for (auto& c : n.conns)
				if (!c->dead && c->outAt < c->out.size())
					Flush(c.get());

			// closed connections
			for (size_t i = 0; i < n.conns.size();)
			{
				Conn* c = n.conns[i].get();
				bool done = c->closeAfterFlush && c->outAt >= c->out.size();
				if (!c->dead && !done)
				{
					i++;
					continue;
				}
				std::unique_ptr<Conn> gone = std::move(n.conns[i]);
				n.conns.erase(n.conns.begin() + (ptrdiff_t)i);
				dgksock::Close(gone->socket);
				if (gone.get() == n.hostConn)
					HostLost(n); // may add the connection to the new host
				else if (n.host && gone->machine != 0 && !done)
					HostDropMachine(n, gone->machine);
			}

			if (n.host && !n.awaiting.empty() && Now() > n.resumeDeadline)
			{
				std::vector<uint32_t> missing = std::move(n.awaiting);
				n.awaiting.clear();
				for (uint32_t id : missing)
					HostDropMachine(n, id);
			}
			n.replied.notify_all();
		}
	}

	void StartWorker(Net& n)
	{
		n.running = true;
		n.worker = std::thread(Worker, &n);
	}

	void StopNet(Net& n)
	{
		if (n.running)
		{
			n.running = false;
			n.worker.join();
		}
		for (auto& c : n.conns) // what was sent last still goes out
		{
			if (!c->dead && c->outAt < c->out.size())
				dgksock::SendAll(c->socket, c->out.data() + c->outAt, (int)(c->out.size() - c->outAt), 1000);
			dgksock::Close(c->socket);
		}
		n.conns.clear();
		for (Socket s : n.listeners) dgksock::Close(s);
		n.listeners.clear();
		dgksock::Close(n.udp);
		n.udp = noSocket;
	}

	// ---------------------------------------------------------------------------
	// DBPro's state (CMultiplayerC.cpp) and its CNetwork
	// ---------------------------------------------------------------------------
	struct NetObject // DBPro's pCNetwork
	{
		int connection = -1;
		std::vector<Session> sessions;
		int session = -1;
		std::unique_ptr<Net> net;
		~NetObject() { if (net) StopNet(*net); }
	};
	std::unique_ptr<NetObject> network;

	int gameSessionActive = 0;   // 0 none, 1 hosting, 2 joined
	uint32_t playerIDs[256] = {};
	bool playerIDsFlagged[256] = {};

	bool netDataExists = false;
	int netDataType = 0;
	uint32_t netDataFrom = 0, netDataTo = 0;
	uint32_t netDataValue = 0;   // integer and float messages
	std::vector<uint8_t> netData; // strings, memblocks and media
	bool netDataHeld = false;

	NetObject& Network()
	{
		if (!network)
			network = std::make_unique<NetObject>();
		return *network;
	}

	struct Locked
	{
		Net* n;
		std::unique_lock<std::mutex> lock;
		explicit Locked(Net* net) : n(net) { if (n) lock = std::unique_lock<std::mutex>(n->mutex); }
	};

	Net* ActiveNet() { return network && network->net && gameSessionActive > 0 ? network->net.get() : nullptr; }

	int FindSeqIdInDatabase(uint32_t dpid)
	{
		int free = -1;
		for (int s = 1; s < 256; s++)
		{
			if (playerIDs[s] == 0 && free == -1) free = s;
			if (playerIDs[s] == dpid) return s;
		}
		if (free == -1)
			return -1;
		playerIDs[free] = dpid;
		return free;
	}

	// Takes the oldest system notice of a kind. DBPro kept one value per kind, so a second
	// player joining before the first was asked for replaced it; here none is lost.
	bool TakeSystemMessage(SystemKind kind, uint32_t* dpid)
	{
		Net* n = network && network->net ? network->net.get() : nullptr;
		if (n == nullptr)
			return false;
		Locked l(n);
		for (auto it = n->system.begin(); it != n->system.end(); ++it)
			if (it->kind == kind)
			{
				if (dpid)
					*dpid = it->dpid;
				n->system.erase(it);
				return true;
			}
		return false;
	}

	// Finds the sessions on the local network (empty address) or at one address
	bool FindSessions(NetObject& o, const std::string& address)
	{
		o.sessions.clear();
		o.session = -1;
		if (!dgksock::Startup())
			return false;
		auto add = [&](Session s) {
			for (const Session& known : o.sessions)
				if (known.id == s.id)
					return;
			o.sessions.push_back(s);
		};
		if (address.empty())
		{
			Socket udp = dgksock::UdpOpen(0, false);
			if (udp == noSocket)
				return false;
			dgksock::UdpSend(udp, "255.255.255.255", dpPort, queryMagic, 4);
			dgksock::UdpSend(udp, "127.0.0.1", dpPort, queryMagic, 4);
			long long end = Now() + findMs;
			uint8_t buffer[2048];
			for (long long left; (left = end - Now()) > 0;)
			{
				std::vector<Socket> readable;
				if (!dgksock::Wait({ udp }, {}, (int)left, &readable, nullptr))
					continue;
				std::string from;
				int got;
				while ((got = dgksock::UdpRecv(udp, buffer, sizeof(buffer), &from, nullptr)) >= 4)
				{
					if (memcmp(buffer, infoMagic, 4) != 0)
						continue;
					Reader r(buffer + 4, (size_t)got - 4);
					Session s;
					if (ReadInfo(r, s))
					{
						s.address = from;
						add(s);
					}
				}
			}
			dgksock::Close(udp);
			return true;
		}
		std::string host = address;
		int port = dpPort;
		size_t colon = host.rfind(':');
		if (colon != std::string::npos)
		{
			port = atoi(host.c_str() + colon + 1);
			host.resize(colon);
		}
		std::string ip = dgksock::Resolve(host);
		Socket s = ip.empty() ? noSocket : dgksock::TcpConnect(ip, port, 2000);
		if (s == noSocket)
			return true; // nobody there: no sessions
		std::vector<uint8_t> query = Frame(kQuery, Writer());
		std::vector<uint8_t> in;
		if (dgksock::SendAll(s, query.data(), (int)query.size(), 2000))
		{
			long long end = Now() + 2000;
			uint8_t buffer[2048];
			for (long long left; (left = end - Now()) > 0;)
			{
				std::vector<Socket> readable;
				if (!dgksock::Wait({ s }, {}, (int)left, &readable, nullptr))
					continue;
				int got = dgksock::Recv(s, buffer, sizeof(buffer));
				if (got <= 0)
					break;
				in.insert(in.end(), buffer, buffer + got);
				if (in.size() >= 5)
				{
					uint32_t length = (uint32_t)in[0] | (uint32_t)in[1] << 8 | (uint32_t)in[2] << 16 | (uint32_t)in[3] << 24;
					if (in.size() >= 4 + (size_t)length)
					{
						Reader r(in.data() + 5, length - 1);
						Session session;
						if (in[4] == kInfo && ReadInfo(r, session))
						{
							session.address = ip;
							add(session);
						}
						break;
					}
				}
			}
		}
		dgksock::Close(s);
		return true;
	}

	// DBPro's QuickStartInit: without a network object, uses the first connection and looks
	// for sessions on the local network
	bool QuickStartInit(int* sessionNumber)
	{
		if (network)
			return true;
		NetObject& o = Network();
		o.connection = 0;
		if (!FindSessions(o, ""))
		{
			Warn("Multiplayer: failed to find a session");
			return false;
		}
		if (sessionNumber)
			*sessionNumber = 0;
		return true;
	}

	bool CreateGame(const char* gamename, const char* name, int playermax, uint32_t flags)
	{
		NetObject& o = Network();
		auto n = std::make_unique<Net>();
		n->host = true;
		n->gameName = gamename;
		n->maxPlayers = playermax;
		n->flags = flags;
		std::random_device random;
		n->sessionId = (uint64_t)random() << 32 | random();
		n->myMachine = n->hostMachine = 1;
		n->nextMachine = 2;
		Socket listener = dgksock::TcpListen(dpPort, &n->listenPort);
		if (listener == noSocket) // another game on this computer has the port: any port does for the local network
			listener = dgksock::TcpListen(0, &n->listenPort);
		if (listener == noSocket)
			return false;
		n->listeners.push_back(listener);
		n->udp = dgksock::UdpOpen(dpPort, true);
		n->machines.push_back({ 1, dgksock::LocalAddress(), n->listenPort });
		n->localPlayer = n->hostPlayer = n->nextDpid++;
		n->players.push_back({ n->localPlayer, 1, name });
		StartWorker(*n);
		o.net = std::move(n);
		return true;
	}

	// 1 joined, 2 player not created, 3 too many players, 0 failed (as CNetwork's JoinNetGame)
	int JoinGame(const Session& session, const char* name)
	{
		auto n = std::make_unique<Net>();
		if (session.flags & sessionMigrateHost)
		{
			Socket listener = dgksock::TcpListen(0, &n->listenPort);
			if (listener != noSocket)
				n->listeners.push_back(listener);
		}
		Socket s = dgksock::TcpConnect(session.address, session.port, 3000);
		if (s == noSocket)
		{
			StopNet(*n);
			return 0;
		}
		std::vector<uint8_t> hello = HelloFrame(name, n->listenPort, 0);
		int result = 0;
		std::vector<uint8_t> in;
		if (dgksock::SendAll(s, hello.data(), (int)hello.size(), 3000))
		{
			long long end = Now() + 5000;
			uint8_t buffer[4096];
			for (long long left; result == 0 && (left = end - Now()) > 0;)
			{
				std::vector<Socket> readable;
				if (!dgksock::Wait({ s }, {}, (int)left, &readable, nullptr))
					continue;
				int got = dgksock::Recv(s, buffer, sizeof(buffer));
				if (got <= 0)
					break;
				in.insert(in.end(), buffer, buffer + got);
				if (in.size() < 5)
					continue;
				uint32_t length = (uint32_t)in[0] | (uint32_t)in[1] << 8 | (uint32_t)in[2] << 16 | (uint32_t)in[3] << 24;
				if (in.size() < 4 + (size_t)length)
					continue;
				Reader r(in.data() + 5, length - 1);
				if (in[4] == kWelcome)
					result = ApplyWelcome(*n, r, false) ? 1 : -1;
				else if (in[4] == kReject)
				{
					uint32_t code = r.U32();
					result = code == 2 || code == 3 ? (int)code : -1;
				}
				else
					result = -1;
				in.erase(in.begin(), in.begin() + 4 + length);
			}
		}
		if (result != 1)
		{
			dgksock::Close(s);
			StopNet(*n);
			return result < 0 ? 0 : result;
		}
		dgksock::SetBlocking(s, false);
		auto c = std::make_unique<Conn>();
		c->socket = s;
		c->address = session.address;
		c->machine = n->hostMachine;
		c->in = std::move(in);
		n->hostConn = c.get();
		n->conns.push_back(std::move(c));
		ParseFrames(*n, n->hostConn); // what came right after the welcome
		StartWorker(*n);
		network->net = std::move(n);
		return 1;
	}

	void FreeNet()
	{
		netData.clear();
		netDataHeld = false;
		network.reset(); // closes the game
	}

	void CloseNetGame()
	{
		gameSessionActive = 0;
		memset(playerIDs, 0, sizeof(playerIDs));
		FreeNet();
	}

	void CoreSendNetMsg(int type, int playerid, const void* data, uint32_t size, int guaranteed)
	{
		(void)guaranteed; // every message is delivered
		Net* n = ActiveNet();
		if (n == nullptr)
			return Warn("Multiplayer: not in a net game session");
		uint32_t dpid = 0;
		if (playerid != 0)
		{
			dpid = playerid >= 1 && playerid <= 255 ? playerIDs[playerid] : 0;
			if (dpid == 0)
				return Warn("Multiplayer: player does not exist");
		}
		std::vector<uint8_t> message(8 + (size_t)size);
		memcpy(message.data(), &type, 4);
		memcpy(message.data() + 4, &size, 4);
		if (size)
			memcpy(message.data() + 8, data, size);
		Locked l(n);
		if (!SendData(*n, dpid, message))
			Warn("Multiplayer: failed to send message");
	}

	// media go through memblock 257, as in DBPro (removed again: DarkGDK's numbers are open-ended)
	constexpr int mediaMemblock = 257;

	void SendMediaMemblock(int type, int playerid, int gua)
	{
		std::vector<unsigned char>* memblock = FindMemblock(mediaMemblock);
		if (memblock)
			CoreSendNetMsg(type, playerid, memblock->data(), (uint32_t)memblock->size(), gua);
		dbDeleteMemblock(mediaMemblock);
	}

	bool ReceivedMediaMemblock()
	{
		if (netData.empty())
			return false;
		memblockRef[mediaMemblock] = netData;
		return true;
	}

	std::string returnString;
}

// ---------------------------------------------------------------------------
// connections and sessions
// ---------------------------------------------------------------------------
void dbPerformChecklistForNetConnections(void)
{
	Network();
	checklist.clear();
	for (int i = 0; i < connectionCount; i++)
	{
		DGKChecklistItem item;
		item.text = connectionNames[i];
		checklist.push_back(item);
	}
}

void dbSetNetConnections(int index) { dbSetNetConnections(index, ""); }

void dbSetNetConnections(int index, const char* ipaddress)
{
	NetObject& o = Network();
	if (index < 1)
		return Warn("Multiplayer: connection number invalid");
	if (index > connectionCount)
		return Warn("Multiplayer: failed to connect");
	o.connection = index - 1;
	if (!FindSessions(o, ipaddress ? ipaddress : ""))
		Warn("Multiplayer: failed to find a session");
}

void dbSetNetConnection(int index) { dbSetNetConnections(index); }
void dbSetNetConnection(int index, const char* ipaddress) { dbSetNetConnections(index, ipaddress); }

// The sessions the last search found (string: game name, value A: players, value B: maximum)
void dbPerformChecklistForNetSessions(void)
{
	NetObject& o = Network();
	checklist.clear();
	for (const Session& s : o.sessions)
	{
		DGKChecklistItem item;
		item.text = s.name;
		item.a = s.players;
		item.b = s.maxPlayers;
		checklist.push_back(item);
	}
}

// String: name, value A: player number, B: unique id, C: 1 for this computer's players,
// D: 1 for the host's player. Player numbers of players that left become free.
void dbPerformChecklistForNetPlayers(void)
{
	checklist.clear();
	Net* n = ActiveNet();
	if (n == nullptr)
		return;
	std::vector<Player> players;
	uint32_t local, host;
	{
		Locked l(n);
		players = n->players; // a client/server client only knows the host's players and its own
		local = n->localPlayer;
		host = n->hostPlayer;
	}
	if (players.size() > 255)
		players.resize(255);
	if (players.empty())
		return;
	memset(playerIDsFlagged, 0, sizeof(playerIDsFlagged));
	for (const Player& p : players)
	{
		DGKChecklistItem item;
		item.text = p.name;
		item.a = FindSeqIdInDatabase(p.dpid);
		if (item.a > 0)
			playerIDsFlagged[item.a] = true;
		item.b = (int)p.dpid;
		item.c = p.dpid == local ? 1 : 0;
		item.d = p.dpid == host ? 1 : 0;
		checklist.push_back(item);
	}
	for (int s = 1; s < 256; s++)
		if (!playerIDsFlagged[s])
			playerIDs[s] = 0;
}

// ---------------------------------------------------------------------------
// games
// ---------------------------------------------------------------------------
static void CreateNetGameWithFlags(const char* gamename, const char* name, int playermax, uint32_t flags)
{
	if (gameSessionActive != 0)
		return Warn("Multiplayer: a net game session already exists");
	if (gamename == nullptr || name == nullptr)
		return Warn("Multiplayer: failed to create net game");
	if (!QuickStartInit(nullptr))
		return Warn("Multiplayer: failed to create net game");
	if (*gamename == 0)
		return Warn("Multiplayer: you must give the net game a name");
	if (*name == 0)
		return Warn("Multiplayer: you must give the player a name");
	if (playermax < 2 || playermax > 255)
		return Warn("Multiplayer: a net game must have between 2 and 255 players");
	if (!CreateGame(gamename, name, playermax, flags))
		return Warn("Multiplayer: failed to create net game");
	gameSessionActive = 1;
	memset(playerIDs, 0, sizeof(playerIDs));
}

void dbCreateNetGame(const char* gamename, const char* name, int playermax)
{
	CreateNetGameWithFlags(gamename, name, playermax, sessionMigrateHost);
}

// Flag 1: hosting passes to another player when the host leaves; 2: client/server game
void dbCreateNetGame(const char* gamename, const char* name, int playermax, int flagnum)
{
	uint32_t flags = 0;
	if (flagnum == 1) flags |= sessionMigrateHost;
	if (flagnum == 2) flags |= sessionClientServer;
	CreateNetGameWithFlags(gamename, name, playermax, flags);
}

static void JoinNetGameInternal(int sessionnum, const char* name, bool warn)
{
	if (gameSessionActive != 0)
		return warn ? Warn("Multiplayer: a net game session already exists") : void();
	if (name == nullptr)
		return warn ? Warn("Multiplayer: you must give the player a name") : void();
	sessionnum -= 1;
	if (!QuickStartInit(&sessionnum))
		return warn ? Warn("Multiplayer: failed to join net game") : void();
	if (sessionnum < 0)
		return warn ? Warn("Multiplayer: session number invalid") : void();
	NetObject& o = Network();
	if (sessionnum >= (int)o.sessions.size())
		return warn ? Warn("Multiplayer: failed to set session") : void();
	o.session = sessionnum;
	if (*name == 0)
		return warn ? Warn("Multiplayer: you must give the player a name") : void();
	int result = JoinGame(o.sessions[(size_t)sessionnum], name);
	if (result == 1)
	{
		gameSessionActive = 2;
		memset(playerIDs, 0, sizeof(playerIDs));
	}
	else if (warn)
		Warn(result == 2 ? "Multiplayer: player not created" : result == 3 ? "Multiplayer: too many players" : "Multiplayer: failed to join net game");
}

// The session number is the index into the sessions checklist
void dbJoinNetGame(int sessionnum, const char* name) { JoinNetGameInternal(sessionnum, name, true); }

void dbFreeNetGame(void) { CloseNetGame(); }

// Joins the first game on the local network, or creates one; returns this player's number
int dbDefaultNetGame(const char* lpGameName, const char* lpPlayerName, int PlayerMax, int FlagNum)
{
	JoinNetGameInternal(1, lpPlayerName, false);
	if (gameSessionActive == 0)
	{
		dbCreateNetGame(lpGameName, lpPlayerName, PlayerMax, FlagNum);
		Net* n = ActiveNet();
		return n ? FindSeqIdInDatabase(n->localPlayer) : 0;
	}
	// the players already there take the first numbers, in their order
	Net* n = ActiveNet();
	std::vector<uint32_t> others;
	uint32_t local;
	{
		Locked l(n);
		for (const Player& p : n->players)
			if (p.dpid != n->localPlayer)
				others.push_back(p.dpid);
		local = n->localPlayer;
	}
	for (uint32_t dpid : others)
		FindSeqIdInDatabase(dpid);
	return FindSeqIdInDatabase(local);
}

// ---------------------------------------------------------------------------
// players
// ---------------------------------------------------------------------------
// Adds another player on this computer: its unique id (0 when not created)
static uint32_t CreatePlayer(Net& n, const char* playername)
{
	std::string name = playername ? playername : "";
	Locked l(&n);
	if (n.lost || name.empty())
		return 0;
	if (n.host)
	{
		if ((int)n.players.size() >= n.maxPlayers)
			return 0;
		return HostAddPlayer(n, name, n.myMachine, 0);
	}
	if (n.hostConn == nullptr)
		return 0;
	uint32_t token = n.nextToken++;
	Writer w;
	w.U32(token).Str(name);
	Queue(n.hostConn, Frame(kCreatePlayer, w));
	n.replied.wait_for(l.lock, std::chrono::seconds(5), [&] { return n.createdReplies.count(token) != 0 || n.hostConn == nullptr; });
	auto it = n.createdReplies.find(token);
	if (it == n.createdReplies.end())
		return 0;
	uint32_t dpid = it->second;
	n.createdReplies.erase(it);
	return dpid;
}

void dbCreateNetPlayer(const char* playername)
{
	Net* n = ActiveNet();
	if (n == nullptr)
		return Warn("Multiplayer: not in a net game session");
	if (CreatePlayer(*n, playername) == 0)
		Warn("Multiplayer: player not created");
}

int dbCreateNetPlayerEx(const char* playername)
{
	Net* n = ActiveNet();
	if (n == nullptr)
	{
		Warn("Multiplayer: not in a net game session");
		return 0;
	}
	uint32_t dpid = CreatePlayer(*n, playername);
	if (dpid == 0)
	{
		Warn("Multiplayer: player not created");
		return 0;
	}
	return FindSeqIdInDatabase(dpid);
}

// Only players on this computer can be destroyed
void dbDestroyNetPlayer(int playerid)
{
	Net* n = ActiveNet();
	if (n == nullptr)
		return Warn("Multiplayer: not in a net game session");
	if (playerid < 1 || playerid > 255)
		return Warn("Multiplayer: player number invalid");
	uint32_t dpid = playerIDs[playerid];
	if (dpid == 0)
		return Warn("Multiplayer: player does not exist");
	bool destroyed = false;
	{
		Locked l(n);
		Player* p = FindPlayer(*n, dpid);
		if (p && p->machine == n->myMachine && !n->lost)
		{
			if (n->host)
				HostRemovePlayer(*n, dpid);
			else if (n->hostConn)
			{
				n->players.erase(std::remove_if(n->players.begin(), n->players.end(), [&](const Player& q) { return q.dpid == dpid; }), n->players.end());
				Writer w;
				w.U32(dpid);
				Queue(n->hostConn, Frame(kDestroyPlayer, w));
			}
			destroyed = true;
		}
	}
	if (destroyed)
		playerIDs[playerid] = 0;
	else
		Warn("Multiplayer: cannot delete player");
}

void dbFreeNetPlayer(int playerid) { dbDestroyNetPlayer(playerid); }

// ---------------------------------------------------------------------------
// sending (player 0: everyone else)
// ---------------------------------------------------------------------------
void dbSendNetMessageInteger(int playerid, int MessageData) { CoreSendNetMsg(1, playerid, &MessageData, 4, 0); }

// The float's bits travel, as in DBPro's SEND NET MESSAGE FLOAT
void dbSendNetMessageFloat(int playerid, float MessageData) { CoreSendNetMsg(2, playerid, &MessageData, 4, 0); }

void dbSendNetMessageString(int playerid, const char* pMessageData)
{
	const char* text = pMessageData ? pMessageData : "";
	CoreSendNetMsg(3, playerid, text, (uint32_t)strlen(text) + 1, 0);
}

void dbSendNetMessageMemblock(int playerid, int mbi) { dbSendNetMessageMemblock(playerid, mbi, 0); }

void dbSendNetMessageMemblock(int playerid, int mbi, int gua)
{
	if (mbi < 1 || mbi > 255)
		return Warn("Multiplayer: memblock number illegal");
	std::vector<unsigned char>* memblock = FindMemblock(mbi);
	if (memblock == nullptr)
		return Warn("Multiplayer: memblock does not exist");
	CoreSendNetMsg(4, playerid, memblock->data(), (uint32_t)memblock->size(), gua);
}

void dbSendNetMessageImage(int playerid, int imageindex, int gua)
{
	if (imageindex < 1)
		return Warn("Multiplayer: image number illegal");
	if (!dbImageExist(imageindex))
		return Warn("Multiplayer: image does not exist");
	dbMakeMemblockFromImage(mediaMemblock, imageindex);
	SendMediaMemblock(5, playerid, gua);
}

void dbSendNetMessageBitmap(int playerid, int bitmapindex, int gua)
{
	if (bitmapindex < 0)
		return Warn("Multiplayer: bitmap number illegal");
	if (bitmapindex != 0 && !dbBitmapExist(bitmapindex))
		return Warn("Multiplayer: bitmap does not exist");
	dbMakeMemblockFromBitmap(mediaMemblock, bitmapindex);
	SendMediaMemblock(6, playerid, gua);
}

void dbSendNetMessageSound(int playerid, int soundindex, int gua)
{
	if (soundindex < 1)
		return Warn("Multiplayer: sound number illegal");
	if (!dbSoundExist(soundindex))
		return Warn("Multiplayer: sound does not exist");
	dbMakeMemblockFromSound(mediaMemblock, soundindex);
	SendMediaMemblock(7, playerid, gua);
}

void dbSendNetMessageMesh(int playerid, int meshindex, int gua)
{
	if (meshindex < 1)
		return Warn("Multiplayer: mesh number illegal");
	if (!dbMeshExist(meshindex))
		return Warn("Multiplayer: mesh does not exist");
	dbMakeMemblockFromMesh(mediaMemblock, meshindex);
	SendMediaMemblock(8, playerid, gua);
}

// ---------------------------------------------------------------------------
// receiving
// ---------------------------------------------------------------------------
// Takes the oldest message off the queue (NET MESSAGE EXISTS is 0 when there was none)
void dbGetNetMessage(void)
{
	Net* n = ActiveNet();
	if (n == nullptr)
		return Warn("Multiplayer: not in a net game session");
	Packet packet;
	bool got = false;
	{
		Locked l(n);
		if (!n->queue.empty())
		{
			packet = std::move(n->queue.front());
			n->queue.pop_front();
			got = true;
		}
	}
	int type = 0;
	uint32_t size = 0;
	if (got && packet.message.size() >= 8)
	{
		memcpy(&type, packet.message.data(), 4);
		memcpy(&size, packet.message.data() + 4, 4);
		size = std::min<uint32_t>(size, (uint32_t)packet.message.size() - 8);
	}
	if (!got || type < 1 || type > 8)
	{
		netDataType = 0;
		netDataExists = false;
		return;
	}
	netData.clear();
	netDataExists = true;
	netDataType = type;
	netDataFrom = packet.from;
	netDataTo = packet.to;
	const uint8_t* data = packet.message.data() + 8;
	if (type <= 2)
	{
		netDataValue = 0;
		memcpy(&netDataValue, data, std::min<uint32_t>(size, 4));
	}
	else
		netData.assign(data, data + size);
}

int dbNetMessageExists(void) { return ActiveNet() && netDataExists ? 1 : 0; }
int dbNetMessageType(void) { return netDataType; }
int dbNetMessagePlayerFrom(void) { return FindSeqIdInDatabase(netDataFrom); }
int dbNetMessagePlayerTo(void) { return FindSeqIdInDatabase(netDataTo); }

int dbNetMessageInteger(void) { return netDataType == 1 ? (int)netDataValue : 0; }

float dbNetMessageFloat(void)
{
	float value = 0.0f;
	if (netDataType == 2)
		memcpy(&value, &netDataValue, 4);
	return value;
}

// The string message; it is cleared once read, as in DBPro
char* dbNetMessageString(void)
{
	returnString.clear();
	if (ActiveNet() && netDataType == 3 && !netData.empty())
		returnString.assign((const char*)netData.data(), strnlen((const char*)netData.data(), netData.size()));
	if (netDataType >= 3)
		netData.clear();
	return (char*)returnString.c_str();
}

// The memblock message (cleared once read, as in DBPro)
void dbNetMessageMemblock(int mbi)
{
	if (netDataType != 4)
		return;
	if (mbi < 1 || mbi > 255)
		return Warn("Multiplayer: memblock number illegal");
	if (netData.empty())
		return Warn("Multiplayer: memblock creation failed");
	memblockRef[mbi] = std::move(netData);
	netData.clear();
}

void dbNetMessageImage(int imageindex)
{
	if (netDataType != 5)
		return;
	if (imageindex < 1)
		return Warn("Multiplayer: image number illegal");
	if (ReceivedMediaMemblock())
		dbMakeImageFromMemblock(imageindex, mediaMemblock);
	dbDeleteMemblock(mediaMemblock);
}

void dbNetMessageBitmap(int bitmapindex)
{
	if (netDataType != 6)
		return;
	if (bitmapindex < 0)
		return Warn("Multiplayer: bitmap number illegal");
	if (ReceivedMediaMemblock())
		dbMakeBitmapFromMemblock(bitmapindex, mediaMemblock);
	dbDeleteMemblock(mediaMemblock);
}

void dbNetMessageSound(int soundindex)
{
	if (netDataType != 7)
		return;
	if (soundindex < 1)
		return Warn("Multiplayer: sound number illegal");
	if (ReceivedMediaMemblock())
		dbMakeSoundFromMemblock(soundindex, mediaMemblock);
	dbDeleteMemblock(mediaMemblock);
}

void dbNetMessageMesh(int meshindex)
{
	if (netDataType != 8)
		return;
	if (meshindex < 1)
		return Warn("Multiplayer: mesh number illegal");
	if (ReceivedMediaMemblock())
		dbMakeMeshFromMemblock(meshindex, mediaMemblock);
	dbDeleteMemblock(mediaMemblock);
}

// ---------------------------------------------------------------------------
// session state: each notice is reported once
// ---------------------------------------------------------------------------
int dbNetSessionExists(void) { return gameSessionActive > 0 ? 1 : 0; }
int dbNetGameExists(void) { return dbNetSessionExists(); }

int dbNetSessionLost(void) { return TakeSystemMessage(sysLost, nullptr) ? 1 : 0; }
int dbNetGameLost(void) { return dbNetSessionLost(); }

// The player number of a player that joined (0 when none)
int dbNetPlayerCreated(void)
{
	uint32_t dpid = 0;
	return TakeSystemMessage(sysCreated, &dpid) ? FindSeqIdInDatabase(dpid) : 0;
}

// The player number of a player that left (0 when none)
int dbNetPlayerDestroyed(void)
{
	uint32_t dpid = 0;
	return TakeSystemMessage(sysDestroyed, &dpid) ? FindSeqIdInDatabase(dpid) : 0;
}

// 1 once this computer has taken over hosting the game
int dbNetGameNowHosting(void) { return TakeSystemMessage(sysHost, nullptr) ? 1 : 0; }

int dbNetBufferSize(void)
{
	Net* n = network && network->net ? network->net.get() : nullptr;
	if (n == nullptr)
		return 0;
	Locked l(n);
	return (int)n->queue.size();
}
