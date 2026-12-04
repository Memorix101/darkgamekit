#include "DGKDisplay.h"
#include "DGKBasic2D.h"
#include "DGKPlatform.h"
#include "DGK3D.h"
#include "DGKBasic3D.h"

#include <rlgl.h>

static bool backbufferLocked = false;

static void CenterWindow()
{
	int monitor = GetCurrentMonitor();
	SetWindowPosition(GetMonitorWidth(monitor) / 2 - GetScreenWidth() / 2, GetMonitorHeight(monitor) / 2 - GetScreenHeight() / 2);
}

// ---------------------------------------------------------------------------
// display mode
// ---------------------------------------------------------------------------
void dbSetDisplayMode(int iWidth, int iHeight, int iDepth, int iVSync, int iMultisampling, int iMultimonitorMode, int iBackbufferWidth, int iBackbufferHeight)
{
	(void)iDepth; (void)iMultisampling; (void)iMultimonitorMode;
	if (iWidth <= 0 || iHeight <= 0)
		return;

	// the back buffer can differ from the window size; it is then shown scaled
	window_width = iBackbufferWidth > 0 ? iBackbufferWidth : iWidth;
	window_height = iBackbufferHeight > 0 ? iBackbufferHeight : iHeight;
	if (!IsWindowReady())
		return;

	if (iVSync)
		SetWindowState(FLAG_VSYNC_HINT);
	else
		ClearWindowState(FLAG_VSYNC_HINT);
	SetWindowSize(iWidth, iHeight);
	CenterWindow();
	ResizeScreen(window_width, window_height);
}

void dbSetDisplayMode(int iWidth, int iHeight, int iDepth) { dbSetDisplayMode(iWidth, iHeight, iDepth, 0, 0, 0, 0, 0); }
void dbSetDisplayMode(int iWidth, int iHeight, int iDepth, int iVSync) { dbSetDisplayMode(iWidth, iHeight, iDepth, iVSync, 0, 0, 0, 0); }
void dbSetDisplayMode(int iWidth, int iHeight, int iDepth, int iVSync, int iMultisampling, int iMultimonitorMode) { dbSetDisplayMode(iWidth, iHeight, iDepth, iVSync, iMultisampling, iMultimonitorMode, 0, 0); }

void dbSetDisplayMode(int iWidth, int iHeight, int iDepth, int iVSync, int iMultisampling, int iMultimonitorMode, int iBackbufferWidth, int iBackbufferHeight, int iVRMode)
{
	(void)iVRMode;
	dbSetDisplayMode(iWidth, iHeight, iDepth, iVSync, iMultisampling, iMultimonitorMode, iBackbufferWidth, iBackbufferHeight);
}

bool dbSetDisplayModeEx(int iWidth, int iHeight, int iDepth, int iMode, int iVertexProcessing, int iLockable)
{
	(void)iMode; (void)iVertexProcessing; (void)iLockable;
	dbSetDisplayMode(iWidth, iHeight, iDepth);
	return true;
}

bool dbSetDisplayModeVSync(int iWidth, int iHeight, int iDepth, int iVSync)
{
	dbSetDisplayMode(iWidth, iHeight, iDepth, iVSync);
	return true;
}

bool dbSetDisplayModeAntialias(int iWidth, int iHeight, int iDepth, int iVSync, int iMultisampling, int iMultimonitorMode)
{
	dbSetDisplayMode(iWidth, iHeight, iDepth, iVSync, iMultisampling, iMultimonitorMode);
	return true;
}

void dbRestoreDisplayMode(void)
{
	if (IsWindowFullscreen())
		ToggleFullscreen();
}

int dbCheckDisplayMode(int iWidth, int iHeight, int iDepth)
{
	(void)iDepth;
	int monitor = GetCurrentMonitor();
	return iWidth > 0 && iHeight > 0 && iWidth <= GetMonitorWidth(monitor) && iHeight <= GetMonitorHeight(monitor) ? 1 : 0;
}

int dbCheckDisplayMode(int iWidth, int iHeight, int iDepth, int iVSync, int iMultisampling, int iMultimonitorMode)
{
	(void)iVSync; (void)iMultisampling; (void)iMultimonitorMode;
	return dbCheckDisplayMode(iWidth, iHeight, iDepth);
}

// raylib cannot enumerate video modes; common resolutions that fit the monitor are listed
void dbPerformChecklistForDisplayModes(void)
{
	static const int modes[][2] = {
		{ 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1280, 720 }, { 1280, 1024 }, { 1366, 768 },
		{ 1600, 900 }, { 1920, 1080 }, { 2560, 1440 }, { 3840, 2160 },
	};
	checklist.clear();
	for (const auto& mode : modes)
	{
		if (!dbCheckDisplayMode(mode[0], mode[1], 32))
			continue;
		for (int depth : { 16, 32 })
		{
			DGKChecklistItem item;
			item.text = std::to_string(mode[0]) + "x" + std::to_string(mode[1]) + "x" + std::to_string(depth);
			item.a = mode[0];
			item.b = mode[1];
			item.c = depth;
			checklist.push_back(item);
		}
	}
}

void dbPerformChecklistForGraphicsCards(void)
{
	checklist.clear();
	DGKChecklistItem item;
	item.text = dbCurrentGraphicsCard();
	checklist.push_back(item);
}

void dbSetGraphicsCard(const char* szName) { (void)szName; }
void dbForceAdapterOrdinal(int iAdapter) { (void)iAdapter; }

void dbSetGamma(int iRed, int iGreen, int iBlue)
{
	gammaRed = iRed;
	gammaGreen = iGreen;
	gammaBlue = iBlue;
}

void dbSetEmulationOn(void) {}
void dbSetEmulationOff(void) {}
int dbEmulationMode(void) { return 0; }
void dbSetNVPerfHUD(int iUse) { (void)iUse; }

void dbClear(int iRed, int iGreen, int iBlue)
{
	dbCLS(dbRGB(iRed, iGreen, iBlue));
}

// ---------------------------------------------------------------------------
// window
// ---------------------------------------------------------------------------
void dbShowWindow(void) { ClearWindowState(FLAG_WINDOW_HIDDEN); }
void dbHideWindow(void) { SetWindowState(FLAG_WINDOW_HIDDEN); }

void dbMaximizeWindow(void)
{
	SetWindowState(FLAG_WINDOW_RESIZABLE); // GLFW only maximises resizable windows
	MaximizeWindow();
}

void dbMinimizeWindow(void) { MinimizeWindow(); }
void dbRestoreWindow(void) { RestoreWindow(); }

void dbSetWindowOn(void)
{
	if (IsWindowFullscreen())
		ToggleFullscreen();
}

void dbSetWindowOff(void)
{
	if (!IsWindowFullscreen())
		ToggleFullscreen();
}

// Changes the window only; the screen resolution stays and is scaled to fit
void dbSetWindowSize(int iWidth, int iHeight)
{
	if (iWidth > 0 && iHeight > 0)
		SetWindowSize(iWidth, iHeight);
}

void dbSetWindowPosition(int iX, int iY) { SetWindowPosition(iX, iY); }

void dbSetWindowTitle(const char* szTitle)
{
	window_title = szTitle ? szTitle : "";
	if (IsWindowReady())
		SetWindowTitle(window_title.c_str());
}

void dbSetWindowLayout(int iStyle, int iCaption, int iIcon)
{
	(void)iIcon;
	if (iStyle == 0 || iCaption == 0)
		SetWindowState(FLAG_WINDOW_UNDECORATED);
	else
		ClearWindowState(FLAG_WINDOW_UNDECORATED);
}

int dbWindowExist(const char* szTitle) { return szTitle && PlatformWindowExists(szTitle) ? 1 : 0; }
void dbWindowToBack(void) { PlatformWindowToBack(""); }
void dbWindowToFront(void) { SetWindowFocused(); }
void dbWindowToBack(const char* szTitle) { PlatformWindowToBack(szTitle ? szTitle : ""); }
void dbWindowToFront(const char* szTitle) { if (szTitle) PlatformWindowToFront(szTitle); }

int dbWindowWidth(void) { return GetScreenWidth(); }
int dbWindowHeight(void) { return GetScreenHeight(); }
int dbDesktopWidth(void) { return GetMonitorWidth(GetCurrentMonitor()); }
int dbDesktopHeight(void) { return GetMonitorHeight(GetCurrentMonitor()); }
int dbGetChildWindowWidth(void) { return GetScreenWidth(); }
int dbGetChildWindowHeight(void) { return GetScreenHeight(); }
int dbGetChildWindowWidth(int iMode) { (void)iMode; return GetScreenWidth(); }
int dbGetChildWindowHeight(int iMode) { (void)iMode; return GetScreenHeight(); }
int dbGetChildWindowX(void) { return (int)GetWindowPosition().x; }
int dbGetChildWindowY(void) { return (int)GetWindowPosition().y; }
void dbSetChildWindowTruePixel(int iMode) { (void)iMode; }

// ---------------------------------------------------------------------------
// back buffer access
// ---------------------------------------------------------------------------
void dbLockBackbuffer(void)
{
	BitmapPixels(0);
	backbufferLocked = true;
}

void dbUnlockBackbuffer(void)
{
	if (!backbufferLocked)
		return;
	backbufferLocked = false;
	if (DGKBitmap* screen = FindBitmap(0))
	{
		Image pixels = screen->pixels;
		screen->pixels = {};
		WriteBitmap(0, pixels);
		screen->pixels = pixels;
		screen->pixelsValid = true;
	}
}

uintptr_t dbGetBackbufferPtr(void)
{
	DGKBitmap* screen = FindBitmap(0);
	return backbufferLocked && screen ? (uintptr_t)screen->pixels.data : 0;
}

int dbGetBackbufferWidth(void) { return window_width; }
int dbGetBackbufferHeight(void) { return window_height; }
int dbGetBackbufferDepth(void) { return 32; }
int dbGetBackbufferPitch(void) { return window_width * 4; }

// ---------------------------------------------------------------------------
// screen quad (DBPro's CreateScreenQUAD): exists once camera 0 renders into an image and
// one of these commands is called; from then on it is drawn over the screen every sync
// (DGKRender.cpp), showing camera 0's image through quad.fx (loaded from the current folder
// as DBPro does) until the program gives it other images or an effect
// ---------------------------------------------------------------------------
static constexpr int screenQuadEffect = 0x7FFF0001; // DBPro's default quad.fx

static bool EnsureScreenQuad()
{
	if (screenQuad)
		return true;
	auto it = cameraRef.find(0);
	if (it == cameraRef.end() || it->second.targetFbo == 0 || it->second.image <= 0)
		return false; // rendering is not separated from the screen
	screenQuad = true;
	screenTexture[0] = it->second.image;
	screenTexture[1] = 0;
	screenEffect = 0;
	if (FileExists("quad.fx"))
	{
		dbLoadEffect("quad.fx", screenQuadEffect, 0);
		if (dbEffectExist(screenQuadEffect))
			screenEffect = screenQuadEffect;
	}
	return true;
}

void dbTextureScreen(int iImage) { dbTextureScreen(0, iImage); }

void dbTextureScreen(int iStage, int iImage)
{
	if (!EnsureScreenQuad())
		return;
	if (iStage >= 0 && iStage < 2)
		screenTexture[iStage] = iImage;
}

void dbSetScreenEffect(int iEffect)
{
	if (!EnsureScreenQuad())
		return;
	if (iEffect > 0 && dbEffectExist(iEffect))
		screenEffect = iEffect;
}

// ---------------------------------------------------------------------------
// head tracking (VR): not supported
// ---------------------------------------------------------------------------

float dbGetTrackingYaw(int iFiltering) { (void)iFiltering; return 0.0f; }
float dbGetTrackingPitch(int iFiltering) { (void)iFiltering; return 0.0f; }
float dbGetTrackingRoll(int iFiltering) { (void)iFiltering; return 0.0f; }
void dbResetTracking(void) {}
int dbResetLeftEye(void) { return 0; }

// ---------------------------------------------------------------------------
// information
// ---------------------------------------------------------------------------
int dbScreenType(void) { return 1; } // hardware accelerated
int dbScreenWidth(void) { return window_width; }
int dbScreenHeight(void) { return window_height; }
int dbScreenDepth(void) { return 32; }
int dbScreenInvalid(void) { return 0; }
int dbScreenFPS(void) { return GetFPS(); }

char* dbCurrentGraphicsCard(void)
{
	return DGKReturnString(std::string("raylib ") + RAYLIB_VERSION + " (OpenGL)");
}

char* dbDirectXVersion(void)
{
	return DGKReturnString(std::string("raylib ") + RAYLIB_VERSION);
}

char* dbDirectXRefreshRate(void)
{
	return DGKReturnString(std::to_string(GetMonitorRefreshRate(GetCurrentMonitor())));
}
