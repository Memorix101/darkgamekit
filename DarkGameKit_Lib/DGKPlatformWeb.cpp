#if defined(__EMSCRIPTEN__)
// The web (Emscripten) side of DGKBase.h's platform functions. The other services of
// DGKPlatform.h come from DGKPlatformPosix.cpp, as on Linux.
#include "DGKBase.h"

#include <emscripten.h>

// A browser shows a frame only when the program returns to it, and DarkGDK and DarkBASIC
// programs never return from their main loop. Asyncify (or JSPI) lets them pause inside it:
// the program waits here until the browser is ready for the next frame.
EM_ASYNC_JS(void, DGKWebNextFrame, (), {
	await new Promise((resolve) => requestAnimationFrame(resolve));
});

// The program's media is packed into /game (see dgk_add_program) and the program runs there.
// DarkBASIC programs name their files the Windows way: "media\ship.x" in any case. The file
// system is built case-insensitive (CASE_INSENSITIVE_FS); backslashes are turned here, where
// every file name enters the file system.
EM_JS(void, DGKWebPrepareFiles, (), {
	if (typeof FS === 'undefined')
		return;
	if (typeof SYSCALLS !== 'undefined' && !SYSCALLS.dgkGetStr) {
		const backslash = String.fromCharCode(92);
		SYSCALLS.dgkGetStr = SYSCALLS.getStr;
		SYSCALLS.getStr = (ptr) => SYSCALLS.dgkGetStr(ptr).split(backslash).join('/');
	}
	try { FS.mkdir('/game'); } catch (e) {}
	FS.chdir('/game');
});

// before the program's own global objects, which may already open files
__attribute__((constructor(101))) static void WebStart()
{
	DGKWebPrepareFiles();
}

static int frameRate = 60;
static bool escapeExits = true;
static bool closing = false;

// Escape ends a program as on the desktop; there is no window to close
bool DGKShouldClose()
{
	if (escapeExits && IsWindowReady() && IsKeyPressed(KEY_ESCAPE))
		closing = true;
	return closing;
}

void DGKSetExitKey(bool enabled)
{
	escapeExits = enabled;
}

// raylib would hold a frame rate by sleeping, which blocks the browser; DGKEndFrame waits for
// display frames instead
void DGKSetFrameRate(int rate)
{
	frameRate = rate;
	SetTargetFPS(0);
}

void DGKEndFrame()
{
	static double next = 0.0;
	DGKWebNextFrame();
	if (frameRate <= 0)
		return;
	// a display faster than the sync rate: let display frames pass
	double now = GetTime();
	while (next - now > 0.004)
	{
		DGKWebNextFrame();
		now = GetTime();
	}
	const double step = 1.0 / frameRate;
	next = now - next < step ? next + step : now + step;
}

void DGKSleep(int ms)
{
	if (ms > 0)
		emscripten_sleep((unsigned int)ms);
}

std::string DGKShaderSource(const char* glsl)
{
	// the shaders are written as GLSL 330; WebGL 2 takes the same code as GLSL ES 3.00
	std::string source = glsl ? glsl : "";
	const std::string desktop = "#version 330";
	if (source.compare(0, desktop.size(), desktop) == 0)
		source.replace(0, desktop.size(), "#version 300 es\nprecision highp float; precision highp int; precision highp sampler2D;");
	return source;
}

#endif
