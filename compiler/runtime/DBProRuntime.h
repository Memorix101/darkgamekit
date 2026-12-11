#pragma once
// DBProRuntime.h - support code for DarkBASIC Professional programs translated by dgkc.
// Every translated program includes this header after DarkGameKit.h. It holds what DBPro's
// compiler and core DLL did for the language itself: arrays and lists, DATA/READ, GOSUB,
// the arithmetic DBPro defines differently from C++, and the checks DBPro's loops made
// (Escape and closing the window end the program; with SYNC OFF the screen refreshes itself).

#include <DarkGameKit.h>
#include <DGKPlatform.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace dbrt
{
// ---------------------------------------------------------------------------------------------
// program control
// ---------------------------------------------------------------------------------------------
[[noreturn]] inline void End()
{
	std::exit(0); // DarkGameKit closes the window and audio device at exit
}

/// The source line of the statement running, for runtime error messages.
inline int line = 0;

/// Counts the passes of DO / WHILE / REPEAT loops and GOTOs (the debugger stops at a breakpoint
/// again when a loop comes back to its line).
inline long long loopCount = 0;

/// Set by the debugger: shows a runtime error in the IDE; true if it did (no message box then).
inline bool (*runtimeErrorHook)(const char* message) = nullptr;

/// Reports a runtime error the way DBPro's EXE did (a message box "Runtime Error 119 -
/// Division by zero at line 12" titled "Error"; with DGK_NO_DIALOGS=1 it goes to stderr) and
/// ends the program.
[[noreturn]] inline void RuntimeError(int code, const char* text)
{
	char message[512];
	std::snprintf(message, sizeof message, "Runtime Error %d - %s at line %d", code, text, line);
	if (!runtimeErrorHook || !runtimeErrorHook(message))
		PlatformMessageBox(message, "Error");
	std::exit(1);
}

/// The project's graphics mode, as DBPro's display types: 0 hidden, 2 desktop (a window without
/// border filling the desktop, the taskbar stays), 3 fullscreen (exclusive), 4 fulldesktop (a window
/// without border covering the whole screen). 1, a window, is how DarkGameKit starts anyway.
/// DGK_WINDOWED=1 keeps the window (for automatic tests).
inline void InitialDisplay(int mode)
{
#if defined(__EMSCRIPTEN__)
	(void)mode; // the page decides how large the program is shown
	return;
#endif
	const char* windowed = std::getenv("DGK_WINDOWED");
	if (windowed && *windowed && std::strcmp(windowed, "0") != 0)
		return;
	switch (mode)
	{
	case 0:
		dbHideWindow();
		break;
	case 2:
		dbSetWindowLayout(0, 0, 0);
		dbMaximizeWindow(); // a window without border maximises to the desktop's work area
		break;
	case 3:
		dbSetWindowOff();
		break;
	case 4:
		dbSetWindowLayout(0, 0, 0);
		dbSetWindowPosition(0, 0);
		dbSetWindowSize(dbDesktopWidth(), dbDesktopHeight());
		break;
	default:
		break;
	}
}

inline bool& SyncOn()
{
	static bool on = false; // DBPro starts with SYNC OFF: the screen refreshes by itself
	return on;
}

/// Called by every loop and backward jump. DBPro's loops let Windows deliver its messages:
/// Escape (unless DISABLE ESCAPEKEY) and closing the window end the program there, and with
/// SYNC OFF the screen is refreshed about 60 times a second.
inline void Tick()
{
	++loopCount;
	static double last = 0;
	double now = GetTime();
	if (now - last >= 1.0 / 60.0)
	{
		last = now;
		if (!SyncOn())
		{
			if (!LoopGDK())
				End();
			return;
		}
	}
	if (IsWindowReady() && DGKShouldClose())
		End();
}

// ---------------------------------------------------------------------------------------------
// strings
// ---------------------------------------------------------------------------------------------
/// A string a DarkGameKit function returned (copied at once: the library reuses its buffers).
inline std::string S(const char* text) { return text ? std::string(text) : std::string(); }
inline std::string S(const std::string& text) { return text; }

/// A string for a C++ parameter declared char* (the function reads it).
inline char* C(const std::string& text) { return const_cast<char*>(text.c_str()); }

/// DBPro compares strings with strcmp: by byte, case matters.
inline int Compare(const std::string& a, const std::string& b) { return std::strcmp(a.c_str(), b.c_str()); }

// ---------------------------------------------------------------------------------------------
// arithmetic DBPro defines differently from C++
// ---------------------------------------------------------------------------------------------
// conversions between number types: float to integer truncates (DBPro's CastFtoL); float to
// dword is clamped to the dword range
template <class To, class From> inline To Num(From value)
{
	if constexpr (std::is_floating_point_v<From> && std::is_integral_v<To>)
	{
		if constexpr (std::is_same_v<To, unsigned int>)
		{
			if (!(value > 0))
				return 0;
			if (value >= 4294967295.0)
				return 4294967295u;
			return (To)value;
		}
		else
			return (To)(long long)value;
	}
	else
		return (To)value;
}

// integer arithmetic wraps around (two's complement), as the x86 code DBPro made
template <class T> inline T Add(T a, T b)
{
	if constexpr (std::is_integral_v<T> && std::is_signed_v<T>)
		return (T)((std::make_unsigned_t<T>)a + (std::make_unsigned_t<T>)b);
	else
		return (T)(a + b);
}
template <class T> inline T Sub(T a, T b)
{
	if constexpr (std::is_integral_v<T> && std::is_signed_v<T>)
		return (T)((std::make_unsigned_t<T>)a - (std::make_unsigned_t<T>)b);
	else
		return (T)(a - b);
}
template <class T> inline T Mul(T a, T b)
{
	if constexpr (std::is_integral_v<T> && std::is_signed_v<T>)
		return (T)((std::make_unsigned_t<T>)a * (std::make_unsigned_t<T>)b);
	else
		return (T)(a * b);
}
template <class T> inline T Neg(T a) { return Sub<T>((T)0, a); }

// division: floats by zero give 0 (DivFFF); integers by zero are runtime error 119.
// DBPro divided dwords with IDIV as well, so they divide as signed 32-bit integers.
template <class T> inline T Div(T a, T b)
{
	if (b == 0)
	{
		if constexpr (std::is_integral_v<T>)
			RuntimeError(119, "Division by zero");
		return 0;
	}
	if constexpr (std::is_integral_v<T> && std::is_unsigned_v<T>)
		return (T)Div<int32_t>((int32_t)a, (int32_t)b);
	else if constexpr (std::is_integral_v<T> && std::is_signed_v<T>)
		if (b == -1)
			return Neg(a); // INT_MIN / -1 would trap
	return (T)(a / b);
}

template <class T> inline T Mod(T a, T b)
{
	if (b == 0)
	{
		if constexpr (std::is_integral_v<T>)
			RuntimeError(119, "Division by zero");
		return 0;
	}
	if constexpr (std::is_floating_point_v<T>)
		return (T)std::fmod((double)a, (double)b);
	else if constexpr (std::is_unsigned_v<T>)
		return (T)Mod<int32_t>((int32_t)a, (int32_t)b);
	else
	{
		if constexpr (std::is_signed_v<T>)
			if (b == -1)
				return 0;
		return (T)(a % b);
	}
}

// ^: integers through (int)pow, double floats rounded through float (DBPro's PowerOOO)
template <class T> inline T Pow(T a, T b)
{
	if constexpr (std::is_same_v<T, double>)
		return (double)(float)std::pow(a, b);
	else if constexpr (std::is_same_v<T, float>)
		return (float)std::pow(a, b);
	else
		return Num<T>(std::pow((long double)a, (long double)b));
}

// shifts: the count is taken modulo the width; >> is a logical shift
template <class T> inline T Shl(T a, long long n)
{
	using U = std::make_unsigned_t<T>;
	return (T)((U)a << (n & (sizeof(T) * 8 - 1)));
}
template <class T> inline T Shr(T a, long long n)
{
	using U = std::make_unsigned_t<T>;
	return (T)((U)a >> (n & (sizeof(T) * 8 - 1)));
}

/// INC / DEC
template <class T> inline void Inc(T& target, T amount) { target = Add<T>(target, amount); }
template <class T> inline void Dec(T& target, T amount) { target = Sub<T>(target, amount); }

/// SELECT compares a number with a CASE literal of the other kind by its bits, as DBPro did
inline unsigned int Bits(float value)
{
	unsigned int bits;
	std::memcpy(&bits, &value, 4);
	return bits;
}

/// INPUT "prompt", variable
template <class T> inline void Input(const std::string& prompt, T& target)
{
	if constexpr (std::is_same_v<T, std::string> || std::is_same_v<T, int> || std::is_same_v<T, float> || std::is_same_v<T, double>)
		dbInput(prompt.c_str(), target);
	else if constexpr (std::is_floating_point_v<T>)
	{
		double value = 0;
		dbInput(prompt.c_str(), value);
		target = (T)value;
	}
	else
	{
		double value = 0;
		dbInput(prompt.c_str(), value);
		target = Num<T>(value);
	}
}

/// The main program ran into a FUNCTION declaration: DBPro stops there.
[[noreturn]] inline void HitFunction()
{
	PlatformMessageBox("You have hit a FUNCTION declaration mid-program!", "Early Exit Error");
	std::exit(1);
}

// ---------------------------------------------------------------------------------------------
// memory addresses. DBPro programs keep addresses (MAKE MEMORY, GET MEMBLOCK PTR, GET PIXELS
// POINTER) in 32-bit variables and calculate with them. On 64-bit systems each address the
// library returns is given a 32-bit stand-in inside a 64 MB window, so ptr + offset still
// leads back to the real memory.
// ---------------------------------------------------------------------------------------------
struct AddressWindows
{
	static constexpr unsigned long long Start = 0x40000000ull;
	static constexpr unsigned long long Size = 0x04000000ull; // 64 MB
	static constexpr int Count = (int)((0x100000000ull - Start) / Size);
	uintptr_t base[Count] = {};
	int used = 0;
	int next = 0;
};

inline AddressWindows& Windows()
{
	static AddressWindows windows;
	return windows;
}

inline unsigned int Ptr32(uintptr_t address)
{
	if constexpr (sizeof(uintptr_t) <= 4)
		return (unsigned int)address;
	else
	{
		if (address == 0)
			return 0;
		AddressWindows& w = Windows();
		for (int i = 0; i < w.used; i++)
			if (address >= w.base[i] && address - w.base[i] < AddressWindows::Size)
				return (unsigned int)(AddressWindows::Start + (unsigned long long)i * AddressWindows::Size + (address - w.base[i]));
		int i = w.used < AddressWindows::Count ? w.used++ : (w.next++ % AddressWindows::Count);
		w.base[i] = address;
		return (unsigned int)(AddressWindows::Start + (unsigned long long)i * AddressWindows::Size);
	}
}

inline uintptr_t Ptr64(unsigned int address)
{
	if constexpr (sizeof(uintptr_t) <= 4)
		return (uintptr_t)address;
	else
	{
		AddressWindows& w = Windows();
		if (address >= AddressWindows::Start)
		{
			unsigned long long offset = address - AddressWindows::Start;
			int i = (int)(offset / AddressWindows::Size);
			if (i < w.used && w.base[i])
				return w.base[i] + (uintptr_t)(offset % AddressWindows::Size);
		}
		return (uintptr_t)address;
	}
}

/// *address
template <class T> inline T& Deref(unsigned int address) { return *(T*)Ptr64(address); }
template <class T, class A> inline T& Deref(A address) { return Deref<T>(Num<unsigned int>(address)); }

// ---------------------------------------------------------------------------------------------
// variables a command fills (READ FILE 1, a): another number type goes through a temporary
// that is written back at the end of the statement
// ---------------------------------------------------------------------------------------------
template <class P, class V> struct NumberOutRef
{
	V& variable;
	P value;
	explicit NumberOutRef(V& v) : variable(v), value(Num<P>(v)) {}
	~NumberOutRef() { variable = Num<V>(value); }
	operator P*() { return &value; }
	operator P&() { return value; }
};
template <class P, class V> inline NumberOutRef<P, V> NumberOut(V& variable) { return NumberOutRef<P, V>(variable); }

struct StringOutRef
{
	std::string& variable;
	std::vector<char> buffer;
	explicit StringOutRef(std::string& v) : variable(v), buffer(65536, '\0')
	{
		std::strncpy(buffer.data(), v.c_str(), buffer.size() - 1);
	}
	~StringOutRef() { variable = buffer.data(); }
	operator char*() { return buffer.data(); }
};
inline StringOutRef StringOut(std::string& variable) { return StringOutRef(variable); }

/// A command DarkGameKit does not provide: reported once, does nothing, gives 0 or "".
inline void Missing(const char* command)
{
	static std::vector<std::string> reported;
	for (auto& r : reported)
		if (r == command)
			return;
	reported.push_back(command);
	std::fprintf(stderr, "DarkGameKit: %s is not provided\n", command);
}
template <class T> inline T Missing(const char* command)
{
	Missing(command);
	return T();
}

// ---------------------------------------------------------------------------------------------
// arrays: DIM a(10) holds elements 0..10. A one-dimensional array is also a list with a
// current index (ARRAY INSERT AT BOTTOM, NEXT ARRAY INDEX, a() for the current element, ...).
// ---------------------------------------------------------------------------------------------
template <class T> struct Array
{
	std::vector<T> items;
	int dims[10] = {};       // the size of each dimension (DIM a(10) -> 11)
	int dimCount = 0;
	unsigned int index = 0;  // the current list element (DBPro keeps -1 below the first)
	bool exists = false;
	const char* name = "";

	void Dim(std::initializer_list<int> sizes)
	{
		int n = 0, newDims[10] = {};
		size_t total = 1;
		for (int s : sizes)
		{
			if (n == 10)
				break;
			newDims[n] = s < 0 ? 0 : s + 1;
			total *= (size_t)newDims[n];
			n++;
		}
		if (n == 0)
		{
			// DIM a(): an empty list
			n = 1;
			total = 0;
		}
		// DIM of an existing array keeps its elements (by flat position), new ones are empty
		dimCount = n;
		std::copy(newDims, newDims + 10, dims);
		if (!exists)
			index = 0;
		items.resize(total);
		exists = true;
	}

	void Undim()
	{
		items.clear();
		items.shrink_to_fit();
		dimCount = 0;
		index = 0;
		exists = false;
	}

	[[noreturn]] void OutOfBounds() const
	{
		RuntimeError(118, "Array does not exist or array subscript out of bounds");
	}

	/// The element at these subscripts: the first varies fastest. As in DBPro only the flat
	/// position is checked (in DIM a(2,2), a(5,0) is element 5).
	T& At(std::initializer_list<long long> subscripts)
	{
		if (!exists)
			OutOfBounds();
		long long offset = 0, stride = 1;
		int d = 0;
		for (long long s : subscripts)
		{
			offset += s * stride;
			stride *= d < dimCount ? dims[d] : 1;
			d++;
		}
		if (offset < 0 || offset >= (long long)items.size())
			OutOfBounds();
		return items[(size_t)offset];
	}

	T& operator()(long long i) { return At({ i }); }
	T& operator()(long long i, long long j) { return At({ i, j }); }
	template <class... I> T& operator()(I... i) { return At({ (long long)i... }); }

	/// name() - the current list element
	T& Current()
	{
		if (!exists || index >= items.size())
			OutOfBounds();
		return items[index];
	}

	void SingleDim() const
	{
		if (dimCount > 1)
			RuntimeError(119, "Array must be single dimension for list commands"); // DBPro's RUNTIMEERROR_ARRAYMUSTBESINGLEDIM
	}

	void Resized()
	{
		if (dimCount <= 1)
		{
			dimCount = 1;
			dims[0] = (int)items.size();
		}
	}

	// the list commands, as DBPro's core DLL implements them
	int Count() const { return exists ? (int)items.size() - 1 : -1; }
	int IndexValid() const { return exists && index < items.size() ? 1 : 0; }
	void IndexToTop() { if (exists) index = 0; }
	void IndexToBottom() { if (exists) index = (unsigned int)items.size() - 1; }
	void Next()
	{
		if (!exists)
			return;
		index++;
		if (index > items.size())
			index = (unsigned int)items.size();
	}
	void Previous()
	{
		if (!exists)
			return;
		index = index > 0 ? index - 1 : (unsigned int)-1;
	}
	void InsertAtBottom(int quantity = 1)
	{
		if (!exists)
			return;
		SingleDim();
		if (quantity < 1)
			quantity = 1;
		items.resize(items.size() + (size_t)quantity);
		index = (unsigned int)(items.size() - (size_t)quantity);
		Resized();
	}
	void InsertAtTop(int quantity = 1)
	{
		if (!exists)
			return;
		SingleDim();
		if (quantity < 1)
			quantity = 1;
		items.insert(items.begin(), (size_t)quantity, T());
		index = 0;
		Resized();
	}
	void InsertAtElement(int element)
	{
		if (!exists)
			return;
		SingleDim();
		if (element < 0 || element >= (int)items.size())
			RuntimeError(120, "Array index invalid"); // RUNTIMEERROR_ARRAYINDEXINVALID
		items.insert(items.begin() + element, T());
		index = (unsigned int)element;
		Resized();
	}
	void DeleteElement(int element)
	{
		if (!exists)
			return;
		SingleDim();
		if (items.empty())
			return;
		if (element < 0 || element >= (int)items.size())
			RuntimeError(120, "Array index invalid");
		items.erase(items.begin() + element);
		if (index >= items.size())
			index = (unsigned int)items.size() - 1;
		Resized();
	}
	void DeleteElement() { if (exists && !items.empty()) DeleteElement((int)index); }
	void Empty()
	{
		if (!exists || items.empty())
			return;
		items.clear();
		index = 0;
		Resized();
	}
	void AddToStack() { InsertAtBottom(); index = (unsigned int)items.size() - 1; }
	void RemoveFromStack()
	{
		SingleDim();
		DeleteElement((int)items.size() - 1);
		index = (unsigned int)items.size() - 1;
	}
	void AddToQueue() { InsertAtBottom(); index = (unsigned int)items.size() - 1; }
	void RemoveFromQueue()
	{
		SingleDim();
		DeleteElement(0);
		index = 0;
	}
	void IndexToStack() { if (exists) index = (unsigned int)items.size() - 1; }
	void IndexToQueue() { if (exists) index = 0; }
};

// ---------------------------------------------------------------------------------------------
// DATA / READ / RESTORE: every DATA item of the program in one table, in source order
// ---------------------------------------------------------------------------------------------
struct DataItem
{
	int kind; // 1 number, 2 string
	double number;
	const char* text;
};

struct DataTable
{
	const DataItem* items = nullptr;
	int count = 0;
	int next = 0;
};

inline DataTable& Data()
{
	static DataTable table;
	return table;
}

inline void Restore(int position = 0) { Data().next = position; }

/// The next item; a number read into a string is "", a string read into a number is 0.
inline const DataItem* ReadItem()
{
	DataTable& d = Data();
	if (d.next >= d.count)
		return nullptr;
	return &d.items[d.next++];
}

template <class T> inline void Read(T& target)
{
	const DataItem* item = ReadItem();
	target = (T)(item && item->kind == 1 ? item->number : 0.0);
}

inline void Read(std::string& target)
{
	const DataItem* item = ReadItem();
	target = item && item->kind == 2 ? item->text : "";
}

// ---------------------------------------------------------------------------------------------
// GOSUB: each function keeps the places to return to on a stack
// ---------------------------------------------------------------------------------------------
inline int PopGosub(std::vector<int>& stack)
{
	if (stack.empty())
		RuntimeError(107, "RETURN without GOSUB");
	int site = stack.back();
	stack.pop_back();
	return site;
}

// ---------------------------------------------------------------------------------------------
// PRINT: DBPro prints integers as 64-bit values and every float through %g as a float
// ---------------------------------------------------------------------------------------------
/// With the environment variable DGKC_ECHO set, PRINT also writes to the console (dgkc's tests).
inline void Echo(const std::string& text, bool newLine)
{
	static const bool echo = std::getenv("DGKC_ECHO") != nullptr;
	if (!echo)
		return;
	std::fputs(text.c_str(), stdout);
	if (newLine)
		std::fputc('\n', stdout);
	std::fflush(stdout);
}

inline void PrintText(const std::string& text, bool newLine)
{
	Echo(text, newLine);
	newLine ? dbPrint(text) : dbPrintC(text);
}

inline void PrintItem(const std::string& value, bool newLine) { PrintText(value, newLine); }
inline void PrintItem(long long value, bool newLine) { PrintText(std::to_string(value), newLine); }
inline void PrintItem(double value, bool newLine)
{
	char buffer[64];
	std::snprintf(buffer, sizeof(buffer), "%g", (float)value);
	PrintText(buffer, newLine);
}
inline void PrintEmpty() { PrintText("", true); }
} // namespace dbrt

#ifdef DGK_DEBUGGER
// ---------------------------------------------------------------------------------------------
// The debugger (programs translated with dgkc --debugger, run by the IDE with DGK_DEBUGGER=1).
// dgkc writes dbg::Stmt(file, line) before the statements of each line, registers the
// variables of the main program, the globals and each function call (dbg::Scope), and describes
// the fields of each TYPE (dbg::Udt). The IDE sends commands on stdin, one per line:
//   break <file> <line>...   the breakpoints of a file (replaces its earlier ones)
//   run                      start the program (after the first breakpoints)
//   pause | continue | next | in | out
//   scopes <frame>           the variables of a stack frame (0: the innermost)
//   vars <ref>               the variables inside a variable (fields, elements)
//   eval <frame> <name>      a variable by name: a, a.field, a(1,2)
// and the program answers on stdout with lines "@@dgkdbg <json>" between its own output.
// Without DGK_DEBUGGER the program runs as usual (the checks cost a test per line).
// ---------------------------------------------------------------------------------------------
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <deque>
#include <iostream>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

namespace dbrt::dbg
{
struct Item;

/// How the debugger shows a C++ type: its DBPro name, its value and its parts.
struct Ops
{
	const char* type;
	std::string (*value)(const void* p);
	void (*children)(const void* p, std::vector<Item>& out); // null: no parts
};

/// A variable (or a field, an element): its name and where its value is.
struct Item
{
	std::string name;
	const void* ptr = nullptr;
	const Ops* ops = nullptr;
	template <class T> static Item Of(const std::string& name, const T& value);
};

/// User-defined types: dgkc specializes this for each TYPE with its name and fields.
template <class T> struct Udt
{
	static constexpr const char* name = "type";
	static void Fields(const T&, std::vector<Item>&) {}
};

template <class T> struct IsArray : std::false_type {};
template <class E> struct IsArray<Array<E>> : std::true_type
{
	using Element = E;
};

inline std::string Json(const std::string& text)
{
	std::string out = "\"";
	for (unsigned char c : text)
	{
		if (c == '"' || c == '\\')
			out += '\\', out += (char)c;
		else if (c == '\n')
			out += "\\n";
		else if (c == '\r')
			out += "\\r";
		else if (c == '\t')
			out += "\\t";
		else if (c < 0x20 || c >= 0x80)
		{
			// DBPro strings are bytes (Windows-1252): as \u00XX they stay valid JSON
			char buffer[8];
			std::snprintf(buffer, sizeof buffer, "\\u%04x", c);
			out += buffer;
		}
		else
			out += (char)c;
	}
	return out + "\"";
}

template <class T> const char* TypeName()
{
	if constexpr (std::is_same_v<T, int>) return "integer";
	else if constexpr (std::is_same_v<T, unsigned int>) return "dword";
	else if constexpr (std::is_same_v<T, unsigned char>) return "byte";
	else if constexpr (std::is_same_v<T, unsigned short>) return "word";
	else if constexpr (std::is_same_v<T, long long>) return "double integer";
	else if constexpr (std::is_same_v<T, float>) return "float";
	else if constexpr (std::is_same_v<T, double>) return "double float";
	else if constexpr (std::is_same_v<T, std::string>) return "string";
	else if constexpr (IsArray<T>::value)
	{
		static const std::string name = std::string(TypeName<typename IsArray<T>::Element>()) + " array";
		return name.c_str();
	}
	else return Udt<T>::name;
}

template <class E> std::string Subscripts(const Array<E>& a, size_t flat)
{
	// the first subscript varies fastest
	std::string s = "(";
	for (int k = 0; k < a.dimCount; k++)
	{
		size_t size = a.dims[k] > 0 ? (size_t)a.dims[k] : 1;
		s += (k > 0 ? "," : "") + std::to_string(flat % size);
		flat /= size;
	}
	return s + ")";
}

template <class T> std::string ValueOf(const void* p)
{
	const T& v = *static_cast<const T*>(p);
	char buffer[64];
	if constexpr (std::is_same_v<T, std::string>)
		return Json(v); // shown in quotes, as JSON escapes it
	else if constexpr (std::is_floating_point_v<T>)
	{
		std::snprintf(buffer, sizeof buffer, "%.*g", std::is_same_v<T, float> ? 9 : 17, (double)v);
		return buffer;
	}
	else if constexpr (std::is_integral_v<T>)
		return std::is_signed_v<T> ? std::to_string((long long)v) : std::to_string((unsigned long long)v);
	else if constexpr (IsArray<T>::value)
	{
		if (!v.exists)
			return "(not dimensioned)";
		std::string s = "dim (";
		for (int k = 0; k < v.dimCount; k++)
			s += (k > 0 ? "," : "") + std::to_string(v.dims[k] - 1);
		return s + ")";
	}
	else
		return std::string("(") + Udt<T>::name + ")";
}

template <class T> void ChildrenOf(const void* p, std::vector<Item>& out)
{
	const T& v = *static_cast<const T*>(p);
	if constexpr (IsArray<T>::value)
	{
		size_t count = v.items.size() < 1000 ? v.items.size() : 1000; // the first 1000 elements
		for (size_t i = 0; i < count; i++)
			out.push_back(Item::Of(Subscripts(v, i), v.items[i]));
	}
	else
		Udt<T>::Fields(v, out);
}

template <class T> const Ops* OpsOf()
{
	constexpr bool parts = !std::is_arithmetic_v<T> && !std::is_same_v<T, std::string>;
	static const Ops ops{ TypeName<T>(), &ValueOf<T>, parts ? &ChildrenOf<T> : nullptr };
	return &ops;
}

template <class T> Item Item::Of(const std::string& name, const T& value)
{
	return Item{ name, &value, OpsOf<T>() };
}

struct Frame
{
	std::string name;
	int file = -1;
	int line = 0;
	std::vector<Item> locals;
};

struct State
{
	bool active = false;
	const char* const* files = nullptr;
	int fileCount = 0;
	std::vector<Frame> frames;
	std::vector<Item> globals;
	std::vector<std::set<int>> breakpoints; // by file
	enum { None, In, Over, Out } step = None;
	size_t stepDepth = 0;
	int prevFile = -1, prevLine = -1;
	long long prevLoop = -1;
	// variable references while stopped: a list (scopes) or an item's parts
	struct Handle { const std::vector<Item>* list; Item item; };
	std::vector<Handle> handles;
	// commands from the reader thread
	std::mutex mutex;
	std::condition_variable wake;
	std::deque<std::string> commands;
	bool closed = false;
	std::atomic<bool> pending{ false };
	std::atomic<bool> pause{ false };
};

inline State& Dbg()
{
	static State state;
	return state;
}

inline void Send(const std::string& json)
{
	std::string text = "@@dgkdbg " + json + "\n";
	std::fwrite(text.data(), 1, text.size(), stdout);
	std::fflush(stdout);
}

inline void ReadCommands()
{
	State& d = Dbg();
	std::string line;
	while (std::getline(std::cin, line))
	{
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		{
			std::lock_guard<std::mutex> lock(d.mutex);
			d.commands.push_back(line);
		}
		if (line == "pause")
			d.pause = true;
		d.pending = true;
		d.wake.notify_all();
	}
	{
		std::lock_guard<std::mutex> lock(d.mutex);
		d.closed = true;
	}
	d.pending = true;
	d.wake.notify_all();
}

/// The next command, waiting for it; false when the IDE has gone.
inline bool NextCommand(std::string& command)
{
	State& d = Dbg();
	std::unique_lock<std::mutex> lock(d.mutex);
	d.wake.wait(lock, [&] { return !d.commands.empty() || d.closed; });
	if (d.commands.empty())
		return false;
	command = d.commands.front();
	d.commands.pop_front();
	return true;
}

/// Commands that also apply while the program runs (breakpoints).
inline void Apply(const std::string& command)
{
	State& d = Dbg();
	if (command.rfind("break ", 0) == 0)
	{
		std::istringstream in(command.substr(6));
		int file = -1, line = 0;
		in >> file;
		if (file < 0 || file >= d.fileCount)
			return;
		d.breakpoints[file].clear();
		while (in >> line)
			d.breakpoints[file].insert(line);
	}
}

inline void ProcessPending()
{
	State& d = Dbg();
	std::deque<std::string> commands;
	bool closed;
	{
		std::lock_guard<std::mutex> lock(d.mutex);
		commands.swap(d.commands);
		closed = d.closed;
		d.pending = false;
	}
	for (const std::string& c : commands)
		Apply(c);
	if (closed)
		d.active = false; // the IDE has gone: run on without it
}

inline int AddHandle(const std::vector<Item>* list, const Item& item)
{
	State& d = Dbg();
	d.handles.push_back({ list, item });
	return (int)d.handles.size();
}

inline std::string Describe(const Item& item)
{
	int ref = item.ops->children ? AddHandle(nullptr, item) : 0;
	return "{\"name\":" + Json(item.name) + ",\"value\":" + Json(item.ops->value(item.ptr)) +
		",\"type\":" + Json(item.ops->type) + ",\"ref\":" + std::to_string(ref) + "}";
}

inline std::string Upper(std::string s)
{
	for (char& c : s)
		c = (char)std::toupper((unsigned char)c);
	return s;
}

/// A variable by name in a frame (then the globals): a, a.field, a(1,2), a(1).field ...
inline bool Find(size_t frame, const std::string& expression, Item& found)
{
	State& d = Dbg();
	std::string text;
	for (char c : expression)
		if (c != ' ' && c != '\t')
			text += c;
	size_t end = text.find_first_of(".(");
	std::string name = Upper(text.substr(0, end));
	bool ok = false;
	for (const auto* list : { &d.frames[frame].locals, &d.globals })
		for (const Item& i : *list)
			if (!ok && Upper(i.name) == name)
				found = i, ok = true;
	while (ok && end != std::string::npos && end < text.size())
	{
		std::string part;
		size_t next;
		if (text[end] == '.')
		{
			next = text.find_first_of(".(", end + 1);
			part = Upper(text.substr(end + 1, next == std::string::npos ? std::string::npos : next - end - 1));
		}
		else
		{
			size_t close = text.find(')', end);
			if (close == std::string::npos)
				return false;
			part = text.substr(end, close - end + 1);
			next = close + 1;
		}
		if (!found.ops->children)
			return false;
		std::vector<Item> parts;
		found.ops->children(found.ptr, parts);
		ok = false;
		for (const Item& p : parts)
			if (!ok && Upper(p.name) == part)
				found = p, ok = true;
		end = next;
	}
	return ok;
}

/// Stops the program and answers the IDE until it continues.
inline void Stopped(const char* reason, const char* text)
{
	State& d = Dbg();
	d.step = State::None;
	d.handles.clear();
	std::string frames;
	for (size_t i = d.frames.size(); i-- > 0;)
		frames += (frames.empty() ? "" : ",") + std::string("{\"name\":") + Json(d.frames[i].name) +
			",\"file\":" + std::to_string(d.frames[i].file) + ",\"line\":" + std::to_string(d.frames[i].line) + "}";
	Send(std::string("{\"event\":\"stopped\",\"reason\":") + Json(reason) + ",\"text\":" + Json(text ? text : "") +
		",\"frames\":[" + frames + "]}");
	std::string command;
	while (NextCommand(command))
	{
		std::istringstream in(command);
		std::string verb;
		in >> verb;
		size_t depth = d.frames.size();
		if (verb == "continue" || verb == "run")
			return;
		if (verb == "next" || verb == "in" || verb == "out")
		{
			d.step = verb == "next" ? State::Over : verb == "in" ? State::In : State::Out;
			d.stepDepth = depth;
			return;
		}
		if (verb == "scopes")
		{
			size_t n = 0;
			in >> n;
			size_t frame = n < depth ? depth - 1 - n : depth - 1;
			int locals = AddHandle(&d.frames[frame].locals, Item{});
			int globals = AddHandle(&d.globals, Item{});
			Send("{\"event\":\"scopes\",\"locals\":" + std::to_string(locals) + ",\"globals\":" + std::to_string(globals) + "}");
		}
		else if (verb == "vars")
		{
			size_t ref = 0;
			in >> ref;
			std::vector<Item> parts;
			const std::vector<Item>* list = &parts;
			if (ref >= 1 && ref <= d.handles.size())
			{
				// copy the handle: Describe adds handles
				State::Handle h = d.handles[ref - 1];
				if (h.list)
					list = h.list;
				else
					h.item.ops->children(h.item.ptr, parts);
			}
			std::string items;
			for (const Item& i : *list)
				items += (items.empty() ? "" : ",") + Describe(i);
			Send("{\"event\":\"vars\",\"vars\":[" + items + "]}");
		}
		else if (verb == "eval")
		{
			size_t n = 0;
			in >> n;
			std::string expression;
			std::getline(in, expression);
			Item found;
			if (Find(n < depth ? depth - 1 - n : depth - 1, expression, found))
				Send("{\"event\":\"eval\",\"found\":true,\"item\":" + Describe(found) + "}");
			else
				Send("{\"event\":\"eval\",\"found\":false}");
		}
		else
			Apply(command);
	}
	d.active = false; // the IDE has gone
}

/// Before each line's statements.
inline void Stmt(int file, int lineNumber)
{
	line = lineNumber;
	State& d = Dbg();
	if (!d.active)
		return;
	Frame& frame = d.frames.back();
	frame.file = file;
	frame.line = lineNumber;
	if (d.pending.load(std::memory_order_relaxed))
	{
		ProcessPending();
		if (!d.active)
			return;
	}
	// a breakpoint stops when its line is reached anew (not again after a block on the same line)
	bool fresh = file != d.prevFile || lineNumber != d.prevLine || loopCount != d.prevLoop;
	d.prevFile = file;
	d.prevLine = lineNumber;
	d.prevLoop = loopCount;
	const char* reason = nullptr;
	if (d.step == State::In || (d.step == State::Over && d.frames.size() <= d.stepDepth) ||
		(d.step == State::Out && d.frames.size() < d.stepDepth))
		reason = "step";
	else if (fresh && file >= 0 && file < d.fileCount && d.breakpoints[file].count(lineNumber))
		reason = "breakpoint";
	if (d.pause.load(std::memory_order_relaxed))
	{
		d.pause = false;
		reason = "pause";
	}
	if (reason)
		Stopped(reason, nullptr);
}

/// A runtime error stops in the debugger (instead of the message box); the program ends after.
inline bool OnRuntimeError(const char* message)
{
	if (!Dbg().active)
		return false;
	std::fprintf(stderr, "%s\n", message);
	std::fflush(stderr);
	Stopped("exception", message);
	return true;
}

/// A function call: its parameters and local variables, while it runs.
struct Scope
{
	bool pushed = false;
	Scope(const char* name, std::initializer_list<Item> locals)
	{
		State& d = Dbg();
		if (!d.active)
			return;
		d.frames.push_back(Frame{ name, -1, 0, locals });
		pushed = true;
	}
	~Scope()
	{
		if (pushed)
			Dbg().frames.pop_back();
	}
	Scope(const Scope&) = delete;
	Scope& operator=(const Scope&) = delete;
};

/// Starts the debugger (with DGK_DEBUGGER set): reports the program's files, takes the
/// breakpoints and waits for "run".
inline void Start(const char* const* files, int fileCount, std::initializer_list<Item> globals, std::initializer_list<Item> mainVariables)
{
	const char* env = std::getenv("DGK_DEBUGGER");
	if (!env || !*env || *env == '0')
		return;
	State& d = Dbg();
	d.active = true;
	d.files = files;
	d.fileCount = fileCount;
	d.breakpoints.resize((size_t)fileCount);
	d.globals = globals;
	d.frames.push_back(Frame{ "main program", -1, 0, mainVariables });
	runtimeErrorHook = &OnRuntimeError;
	std::string list;
	for (int i = 0; i < fileCount; i++)
		list += (i > 0 ? "," : "") + Json(files[i]);
	Send("{\"event\":\"hello\",\"files\":[" + list + "]}");
	std::thread(ReadCommands).detach();
	std::string command;
	while (NextCommand(command))
	{
		if (command == "run")
			return;
		Apply(command);
	}
	d.active = false;
}
} // namespace dbrt::dbg
#endif // DGK_DEBUGGER
